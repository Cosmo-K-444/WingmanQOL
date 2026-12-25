import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import App from './App';
import './styles.css';

// Load WingmanDisplay fonts without touching companion/index.html metadata.
if (typeof document !== 'undefined' && !document.querySelector('link[data-wingman-fonts]')) {
  const link = document.createElement('link');
  link.rel = 'stylesheet';
  link.href = './fonts/wingman-fonts.css';
  link.setAttribute('data-wingman-fonts', '1');
  document.head.appendChild(link);
}

createRoot(document.getElementById('root')!).render(<StrictMode><App /></StrictMode>);
