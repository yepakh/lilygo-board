import { defineConfig } from 'vite';
export default defineConfig({build:{outDir:'../service/frontend-dist',emptyOutDir:true},server:{proxy:{'/api':'http://localhost:8081'}}});
