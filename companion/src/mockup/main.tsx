import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import MirrorFrontPanelMockup from './MirrorFrontPanelMockup';

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <MirrorFrontPanelMockup />
  </StrictMode>,
);
