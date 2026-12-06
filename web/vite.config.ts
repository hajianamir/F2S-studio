import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

export default defineConfig({
  plugins: [react()],
  server: {
    // The hosted preview terminates requests on an *.e2b.app hostname.
    allowedHosts: [".e2b.app"],
    // Keep browser calls same-origin in local development; the API stays local.
    proxy: {
      "/api": {
        target: "http://127.0.0.1:5031",
        changeOrigin: true,
      },
    },
  },
});
