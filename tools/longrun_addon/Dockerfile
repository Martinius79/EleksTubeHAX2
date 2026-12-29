# SPDX-License-Identifier: GPL-3.0-or-later
FROM python:3.13-alpine
RUN apk add --no-cache tzdata
COPY longrun.py server.py index.html /app/
CMD ["python", "-u", "/app/server.py"]
