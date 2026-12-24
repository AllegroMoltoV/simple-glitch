FROM ubuntu:26.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl cmake g++ make libsimde-dev qt6-base-dev libqt6svg6-dev qt6-svg-plugins xvfb xauth dbus-x11 libgl1-mesa-dri mesa-utils openbox python3 ffmpeg fonts-noto-cjk
RUN curl -fL --retry 2 https://github.com/obsproject/obs-studio/releases/download/33.0.3/OBS-Studio-33.0.3-Ubuntu-26.04-x86_64.deb -o /tmp/obs.deb && echo '5056f517efafcf720047fb3848e5c04398ddbd9caea548f5e2024ed32c97689a  /tmp/obs.deb' | sha256sum -c && apt-get install -y --no-install-recommends /tmp/obs.deb && ldconfig
WORKDIR /src
