#include "ghostcore_ai/screen_agent.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <sstream>

namespace ghostcore_ai {

std::atomic<bool> g_agent_abort{false};

void trigger_agent_abort() noexcept {
    g_agent_abort.store(true, std::memory_order_release);
}

void reset_agent_abort() noexcept {
    g_agent_abort.store(false, std::memory_order_release);
}

bool is_agent_aborted() noexcept {
    return g_agent_abort.load(std::memory_order_acquire);
}

VirtualDesktopPoint norm_to_virtual_desktop_abs(
    double x_norm,
    double y_norm,
    const ScreenRect& monitor_rect,
    const ScreenRect& virtual_desktop_rect) noexcept {
    VirtualDesktopPoint out{};

    const double nx = std::clamp(x_norm, 0.0, 1000.0) / 1000.0;
    const double ny = std::clamp(y_norm, 0.0, 1000.0) / 1000.0;

    const int monW = std::max(1, monitor_rect.width());
    const int monH = std::max(1, monitor_rect.height());

    const double px = static_cast<double>(monitor_rect.left) + nx * static_cast<double>(monW - 1);
    const double py = static_cast<double>(monitor_rect.top) + ny * static_cast<double>(monH - 1);

    out.pixel_x = static_cast<int>(std::floor(px + 0.5));
    out.pixel_y = static_cast<int>(std::floor(py + 0.5));

    const double virtSpanX = static_cast<double>(std::max(1, virtual_desktop_rect.width() - 1));
    const double virtSpanY = static_cast<double>(std::max(1, virtual_desktop_rect.height() - 1));

    const double absXf =
        ((px - static_cast<double>(virtual_desktop_rect.left)) / virtSpanX) * 65535.0;
    const double absYf =
        ((py - static_cast<double>(virtual_desktop_rect.top)) / virtSpanY) * 65535.0;

    out.abs_x = std::clamp(static_cast<int>(std::lround(absXf)), 0, 65535);
    out.abs_y = std::clamp(static_cast<int>(std::lround(absYf)), 0, 65535);
    return out;
}

std::string_view action_type_to_string(ScreenActionType type) noexcept {
    switch (type) {
        case ScreenActionType::Click:
            return "click";
        case ScreenActionType::Type:
            return "type";
        case ScreenActionType::Scroll:
            return "scroll";
        case ScreenActionType::Done:
            return "done";
        case ScreenActionType::AskUser:
            return "ask_user";
        case ScreenActionType::Invalid:
        default:
            return "invalid";
    }
}

namespace {

bool is_word_char(char c) noexcept {
    return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

bool contains_whole_word_or_prefix(std::string_view haystackLower, std::string_view verb) noexcept {
    std::size_t pos = 0;
    while ((pos = haystackLower.find(verb, pos)) != std::string_view::npos) {
        const bool leftOk = (pos == 0) || !is_word_char(haystackLower[pos - 1]);
        const std::size_t after = pos + verb.size();
        // Allow inflections like "submit/submitting/submitted", "delete/deleting", "pay/payment/paying"
        // while rejecting unrelated words like "display" (left boundary fails!).
        if (leftOk) {
            if (after == haystackLower.size() || !is_word_char(haystackLower[after])) {
                return true;
            }
            const std::string_view tail = haystackLower.substr(after);
            if (tail.starts_with("s") || tail.starts_with("ed") || tail.starts_with("ing") ||
                tail.starts_with("ted") || tail.starts_with("ting") || tail.starts_with("ment") ||
                tail.starts_with("ation")) {
                return true;
            }
        }
        pos += 1;
    }
    return false;
}

std::string_view extract_json_object(std::string_view text) {
    // Strip markdown fences or surrounding prose by locating outermost '{' .. '}'.
    const std::size_t firstBrace = text.find('{');
    const std::size_t lastBrace = text.rfind('}');
    if (firstBrace == std::string_view::npos || lastBrace == std::string_view::npos ||
        lastBrace <= firstBrace) {
        return text;
    }
    return text.substr(firstBrace, lastBrace - firstBrace + 1);
}

ScreenActionType parse_action_type(std::string_view actionStr) {
    const std::string lower = to_lower_ascii(actionStr);
    if (lower == "click") {
        return ScreenActionType::Click;
    }
    if (lower == "type") {
        return ScreenActionType::Type;
    }
    if (lower == "scroll") {
        return ScreenActionType::Scroll;
    }
    if (lower == "done") {
        return ScreenActionType::Done;
    }
    if (lower == "ask_user") {
        return ScreenActionType::AskUser;
    }
    return ScreenActionType::Invalid;
}

}  // namespace

bool contains_risky_keyword(std::string_view text) noexcept {
    if (text.empty()) {
        return false;
    }
    const std::string lower = to_lower_ascii(text);
    constexpr std::array<std::string_view, 6> kRiskyVerbs = {
        "submit",
        "delete",
        "purchase",
        "pay",
        "confirm",
        "send",
    };
    for (const auto verb : kRiskyVerbs) {
        if (contains_whole_word_or_prefix(lower, verb)) {
            return true;
        }
    }
    return false;
}

bool is_action_risky(const PlannedAction& action) noexcept {
    return action.is_risky ||
           contains_risky_keyword(action.label) ||
           contains_risky_keyword(action.intent);
}

ScreenAgentPlanner::ScreenAgentPlanner(std::shared_ptr<IHttpTransport> transport)
    : router_(std::move(transport)) {}

PlannedAction ScreenAgentPlanner::parse_action_json(std::string_view raw_text) {
    PlannedAction out{};
    out.raw_json.assign(raw_text.begin(), raw_text.end());

    if (raw_text.empty()) {
        out.error_message = "Planner returned empty response (check provider model/quota).";
        return out;
    }

    const std::string_view jsonSlice = extract_json_object(raw_text);
    const auto parsed = nlohmann::json::parse(jsonSlice, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        out.error_message = "Planner returned non-JSON response.";
        return out;
    }

    if (!parsed.contains("action") || !parsed["action"].is_string()) {
        out.error_message = "Missing required 'action' field in planner JSON.";
        return out;
    }

    out.action = parse_action_type(parsed["action"].get<std::string>());
    if (out.action == ScreenActionType::Invalid) {
        out.error_message = "Unknown action type: " + parsed["action"].get<std::string>();
        return out;
    }

    if (parsed.contains("x_norm") && parsed["x_norm"].is_number()) {
        out.x_norm = std::clamp(parsed["x_norm"].get<double>(), 0.0, 1000.0);
    }
    if (parsed.contains("y_norm") && parsed["y_norm"].is_number()) {
        out.y_norm = std::clamp(parsed["y_norm"].get<double>(), 0.0, 1000.0);
    }
    if (parsed.contains("text") && parsed["text"].is_string()) {
        out.text = parsed["text"].get<std::string>();
    }
    if (parsed.contains("label") && parsed["label"].is_string()) {
        out.label = parsed["label"].get<std::string>();
    }
    if (parsed.contains("intent") && parsed["intent"].is_string()) {
        out.intent = parsed["intent"].get<std::string>();
    }
    if (parsed.contains("confidence") && parsed["confidence"].is_number()) {
        out.confidence = std::clamp(parsed["confidence"].get<double>(), 0.0, 1.0);
    }
    if (parsed.contains("is_risky") && parsed["is_risky"].is_boolean()) {
        out.is_risky = parsed["is_risky"].get<bool>();
    }

    // Enforce local risky-keyword guardrail regardless of what the model reported.
    out.is_risky = is_action_risky(out);
    return out;
}

PlannedAction ScreenAgentPlanner::plan_next_step(
    const std::vector<ProviderConfig>& providers,
    std::string_view goal,
    std::string_view base64_jpeg,
    int logical_width,
    int logical_height,
    const std::vector<std::string>& step_history,
    const StreamCallbacks& callbacks,
    std::atomic<bool>& cancel_flag) const {
    PlannedAction out{};

    if (is_agent_aborted() || cancel_flag.load(std::memory_order_relaxed)) {
        out.error_message = "Aborted by kill switch.";
        return out;
    }

    StreamRequest req{};
    req.needs_vision = true;
    req.temperature = 0.1f;
    req.max_tokens = 384;

    req.messages.push_back(ChatMessage{
        .role = "system",
        .text =
            "You are GhostCore's Vision-to-Click Screen Agent. Respond ONLY with a single raw JSON "
            "object matching this exact schema (no markdown, no explanation):\n"
            "{ \"action\": \"click\" | \"type\" | \"scroll\" | \"done\" | \"ask_user\", "
            "\"x_norm\": 0..1000, \"y_norm\": 0..1000, \"text\": \"...\", \"label\": \"...\", "
            "\"intent\": \"...\", \"confidence\": 0.0..1.0, \"is_risky\": bool }\n"
            "Coordinates x_norm and y_norm are normalized [0..1000] relative to the screenshot. "
            "Set is_risky=true for any submit, delete, purchase, pay, confirm, or send action.",
    });

    std::ostringstream userPrompt;
    userPrompt << "Goal: " << goal << "\n";
    userPrompt << "Logical Screen Resolution: " << logical_width << "x" << logical_height << "\n";
    if (!step_history.empty()) {
        userPrompt << "Previous Steps:\n";
        for (const auto& step : step_history) {
            userPrompt << "- " << step << "\n";
        }
    }
    userPrompt << "Return the single next JSON action.";

    req.messages.push_back(ChatMessage{
        .role = "user",
        .text = userPrompt.str(),
        .image_base64_jpegs = {std::string(base64_jpeg)},
    });

    // Combine local cancel_flag and global kill switch.
    std::atomic<bool> combinedCancel{false};
    StreamCallbacks wrappedCbs = callbacks;
    wrappedCbs.on_token = [&](std::string_view tok) {
        if (is_agent_aborted() || cancel_flag.load(std::memory_order_relaxed)) {
            combinedCancel.store(true, std::memory_order_relaxed);
            return;
        }
        if (callbacks.on_token) {
            callbacks.on_token(tok);
        }
    };

    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto streamResult = router_.stream_chat(providers, req, wrappedCbs, combinedCancel);
        if (is_agent_aborted() || streamResult.cancelled ||
            cancel_flag.load(std::memory_order_relaxed)) {
            out.error_message = "Aborted by kill switch.";
            return out;
        }

        if (!streamResult.success) {
            out.error_message = streamResult.error_message.empty()
                ? "Vision planner request failed."
                : streamResult.error_message;
            return out;
        }

        out = parse_action_json(streamResult.full_text);
        out.provider_used = streamResult.provider_used;
        if (out.valid()) {
            return out;
        }

        // Retry once with an explicit JSON-only reminder if the model returned prose or empty text.
        if (attempt == 0) {
            req.messages.push_back(ChatMessage{
                .role = "user",
                .text =
                    "Your previous output was not valid JSON. Output ONLY one raw JSON object "
                    "starting with { and ending with } matching the schema.",
            });
        }
    }
    return out;
}

}  // namespace ghostcore_ai
