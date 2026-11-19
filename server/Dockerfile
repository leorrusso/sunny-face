FROM python:3.12-alpine
RUN mkdir -p /app /data
COPY app.py /app/app.py
ENV PYTHONUNBUFFERED=1 DATA_DIR=/data PORT=8080
EXPOSE 8080
HEALTHCHECK --interval=30s --timeout=3s CMD wget -qO- http://127.0.0.1:8080/health || exit 1
CMD ["python", "/app/app.py"]
