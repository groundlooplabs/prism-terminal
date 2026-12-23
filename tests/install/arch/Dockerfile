FROM archlinux:latest
RUN pacman -Syu --noconfirm --needed \
      base-devel cmake ninja pkgconf git sudo \
      qt6-base qt6-declarative qt6-wayland \
      freetype2 fontconfig harfbuzz tomlplusplus \
      desktop-file-utils mesa xorg-server-xvfb xorg-xauth \
  && useradd -m builder \
  && echo 'builder ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/builder
USER builder
WORKDIR /home/builder
