FROM python:3.11-slim

WORKDIR /app

COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY simulator.py .

# Create directory for certificates
RUN mkdir -p /app/certs

ENTRYPOINT ["python", "simulator.py"]
CMD ["--devices", "10", "--interval", "5"]
