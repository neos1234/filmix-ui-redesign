ARG BUILD_FROM=node:24-trixie-slim
FROM ${BUILD_FROM}

ENV PLAYWRIGHT_BROWSERS_PATH=/ms-browsers
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates xvfb fluxbox xauth x11-xserver-utils tigervnc-scraping-server \
    fonts-dejavu-core fonts-noto-core util-linux \
    && groupadd --gid 10001 filmix-browser \
    && useradd --uid 10001 --gid 10001 --home-dir /data/chromium --no-create-home --shell /usr/sbin/nologin filmix-browser \
    && mkdir -p /data /tmp/.X11-unix \
    && chmod 1777 /tmp/.X11-unix \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY package*.json ./
RUN npm ci --omit=dev \
    && ./node_modules/.bin/playwright install --with-deps --no-shell chromium \
    && chmod -R a+rX /ms-browsers \
    && rm -rf /var/lib/apt/lists/*
COPY src ./src
COPY public ./public
RUN ./node_modules/.bin/esbuild public/browser-entry.js --bundle --format=esm --outfile=public/browser-viewer.js
COPY run.sh /run.sh
COPY browser-chromium.sh /usr/local/bin/filmix-chromium
RUN chmod a+x /run.sh /usr/local/bin/filmix-chromium

EXPOSE 8099
CMD [ "/run.sh" ]
