FROM node:24-alpine AS build
WORKDIR /app
COPY package.json package-lock.json ./
RUN npm ci --include=dev
COPY tsconfig.json ./
COPY src ./src
RUN npm run build

# Hosted runtime intentionally has no native transport, host controls, QNX
# source/tools, SSH keys, SDK files, test fixtures or dependency directory.
FROM node:24-alpine
WORKDIR /app
ENV NODE_ENV=production PATIENTFENCE_MODE=hosted-replay
COPY package.json server.mjs ./
COPY hosted ./hosted
COPY data ./data
COPY public/hosted.html public/styles.css public/hosted.css ./public/
COPY --from=build /app/public/dist/hosted.js /app/public/dist/components.js /app/public/dist/adapter.js /app/public/dist/model.js ./public/dist/
USER node
CMD ["node", "server.mjs"]
