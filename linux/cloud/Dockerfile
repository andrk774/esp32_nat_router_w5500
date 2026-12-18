FROM python:3.13-slim-trixie
WORKDIR /opt/routerbox
COPY companion/requirements.txt ./
RUN python -m pip install --no-cache-dir -r requirements.txt tzdata
COPY companion/ ./
RUN chmod -R a+rX /opt/routerbox
USER 65532:65532
ENTRYPOINT ["python", "-B", "-u", "service.py", "/var/lib/routerbox/config.toml"]
CMD ["--check"]
