import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';

export default defineConfig({
  base: './',
  plugins: [react()],
  build: {
    outDir: 'dist-mockup',
    emptyOutDir: true,
    rollupOptions: {
      input: 'mockup.html',
    },
  },
  server: { host: true },
  preview: { host: true },
});
