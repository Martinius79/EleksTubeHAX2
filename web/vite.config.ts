// SPDX-License-Identifier: GPL-3.0-or-later
// Builds the web UI into one self-contained dist/index.html (embedded in the firmware, P4.6).
// Development against a clock: DEVICE=http://<host>.local npm run dev
import preact from '@preact/preset-vite';
import { defineConfig } from 'vite';
import { viteSingleFile } from 'vite-plugin-singlefile';

const device = process.env.DEVICE;

export default defineConfig({
  plugins: [preact(), viteSingleFile()],
  build: { target: 'es2020', reportCompressedSize: true },
  server: device ? { proxy: { '/api': { target: device, changeOrigin: true } } } : {},
});
