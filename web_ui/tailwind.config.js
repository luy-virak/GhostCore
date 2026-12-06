/** @type {import('tailwindcss').Config} */
export default {
  darkMode: 'class',
  content: ['./index.html', './src/**/*.{ts,tsx}'],
  theme: {
    extend: {
      colors: {
        'glass-surface': '#14161B',
        'on-glass-surface': '#F9FAFB',
        'surface-elevated': '#1A1B21',
        'surface-code': '#0D0F13',
        'on-surface-code': '#E2E2E9',
        'surface-pill': '#23262F',
        'text-primary': '#F9FAFB',
        'text-secondary': '#9CA3AF',
        'accent-sparkle': '#60A5FA',
        'accent-purple': '#C084FC',
        'accent-cyan': '#22D3EE',
        'status-cyan': '#083344',
        'on-status-cyan': '#67E8F9',
        'status-danger': '#450A0A',
        'on-status-danger': '#FCA5A5',
        'status-hidden': '#003824',
        'on-status-hidden': '#4EDEA3',
        'status-nofocus': '#002E6A',
        'on-status-nofocus': '#ADC6FF',
        'status-amber': '#2A1700',
        'on-status-amber': '#FFB95F',
      },
      borderRadius: {
        sm: '6px',
        DEFAULT: '8px',
        md: '10px',
        lg: '14px',
      },
    },
  },
  plugins: [],
};
