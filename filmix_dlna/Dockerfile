ARG BUILD_FROM
FROM ${BUILD_FROM}

RUN apk add --no-cache nodejs npm chromium tigervnc xauth xset su-exec font-dejavu font-noto \
    && addgroup -g 10001 filmix-browser \
    && adduser -D -H -h /data/chromium -u 10001 -G filmix-browser filmix-browser \
    && mkdir -p /data /tmp/.X11-unix \
    && chmod 1777 /tmp/.X11-unix

WORKDIR /app
COPY package*.json ./
RUN npm ci --omit=dev
COPY src ./src
COPY public ./public
RUN ./node_modules/.bin/esbuild public/browser-entry.js --bundle --format=esm --outfile=public/browser-viewer.js
COPY run.sh /run.sh
COPY browser-chromium.sh /usr/local/bin/filmix-chromium
RUN chmod a+x /run.sh /usr/local/bin/filmix-chromium

EXPOSE 8099
CMD [ "/run.sh" ]
