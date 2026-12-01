# Installed WheelOS Core command wrappers on PATH without altering global
# LD_LIBRARY_PATH or PYTHONPATH; each wrapper isolates its own runtime root.
_wheelos_prepend_path() {
  if [ -d "$1" ]; then
    case ":${PATH:-}:" in
      *":$1:"*) ;;
      *) PATH="$1${PATH:+:$PATH}" ;;
    esac
  fi
}

_wheelos_prepend_path /opt/wheelos/core/bin/commands

if [ -d /opt/wheelos/current ]; then
  _wheelos_prepend_path /opt/wheelos/current/bin/commands
  for _wheelos_mod_bin in /opt/wheelos/current/bin/modules/*; do
    _wheelos_prepend_path "$_wheelos_mod_bin"
  done
  unset _wheelos_mod_bin
fi

export PATH
unset -f _wheelos_prepend_path
