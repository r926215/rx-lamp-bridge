FROM python:3.12-slim
RUN apt-get update && apt-get install -y --no-install-recommends bluez && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY rxlight ./rxlight
ENV RX_STATE=/data/rxlight.json RX_BACKEND=hci RX_HCI=0
CMD ["python3", "-m", "rxlight.mqtt_bridge"]
