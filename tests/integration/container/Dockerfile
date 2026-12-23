# Prism shell-integration dotfile compatibility matrix (T4.4).
# Builds an Arch container with real bash/zsh/fish, oh-my-zsh,
# zsh-autosuggestions, zsh-syntax-highlighting, powerlevel10k, starship and
# fisher, plus per-plugin HOME fixtures used by test_compat_matrix.
FROM archlinux:latest

RUN pacman -Syu --noconfirm --needed \
      base-devel cmake ninja git zsh fish starship pkgconf \
      qt6-base qt6-declarative freetype2 fontconfig harfbuzz tomlplusplus \
 && pacman -Scc --noconfirm

RUN git clone --depth=1 https://github.com/ohmyzsh/ohmyzsh.git /opt/oh-my-zsh \
 && git clone --depth=1 https://github.com/zsh-users/zsh-autosuggestions \
      /opt/oh-my-zsh/custom/plugins/zsh-autosuggestions \
 && git clone --depth=1 https://github.com/zsh-users/zsh-syntax-highlighting \
      /opt/oh-my-zsh/custom/plugins/zsh-syntax-highlighting \
 && git clone --depth=1 https://github.com/romkatv/powerlevel10k.git \
      /opt/oh-my-zsh/custom/themes/powerlevel10k \
 && git clone --depth=1 https://github.com/jorgebucaran/fisher /opt/fisher

COPY zshrc-omz /root/compat-omz/.zshrc
COPY zshrc-p10k /root/compat-p10k/.zshrc
COPY zshrc-starship /root/compat-starship/.zshrc
COPY fish-config.fish /root/compat-fish/.config/fish/config.fish

RUN mkdir -p /root/compat-fish/.config/fish/functions \
 && cp /opt/fisher/functions/fisher.fish /root/compat-fish/.config/fish/functions/fisher.fish \
 && chmod -R a+rwX /root/compat-omz /root/compat-p10k /root/compat-starship /root/compat-fish

ENV PRISM_COMPAT_ZSH_HOMES=/root/compat-omz:/root/compat-p10k:/root/compat-starship
ENV PRISM_COMPAT_FISH_HOME=/root/compat-fish
