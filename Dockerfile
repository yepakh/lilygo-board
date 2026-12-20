FROM node:22-alpine AS frontend
WORKDIR /build/frontend
COPY frontend/package.json frontend/package-lock.json ./
RUN npm ci --no-audit --no-fund
COPY frontend/index.html frontend/vite.config.js ./
COPY frontend/src ./src
RUN npm run build

FROM python:3.12-slim
RUN groupadd --system lilygo && useradd --system --gid lilygo --home-dir /app lilygo \
    && mkdir -p /app /data && chown lilygo:lilygo /app /data
WORKDIR /app
COPY service/server.py service/repository.py service/configuration.py service/base_firmware.py service/diagnostics.py ./
COPY --from=frontend /build/service/frontend-dist ./frontend-dist
USER lilygo
EXPOSE 8080
CMD ["python", "server.py", "--host", "0.0.0.0", "--port", "8080", "--data", "/data/firmware.sqlite3"]
