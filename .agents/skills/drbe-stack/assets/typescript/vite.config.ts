import { readFileSync } from "node:fs";
import react from "@vitejs/plugin-react";
import { defineConfig } from "vite";

// The VERSION file at the repository root is the single source of the version.
const version = readFileSync(new URL("../../VERSION", import.meta.url), "utf8").trim();

export default defineConfig({
  plugins: [react()],
  define: { __APP_VERSION__: JSON.stringify(version) },
});
