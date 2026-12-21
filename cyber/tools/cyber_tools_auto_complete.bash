# usage: source cyber_tools_auto_complete.bash

function _cyber_launch_complete() {
  COMPREPLY=()
  local word=${COMP_WORDS[COMP_CWORD]}
  local cmd=${COMP_WORDS[COMP_CWORD-1]}
  case $cmd in
  'cyber_launch')
    COMPREPLY=( $(compgen -W "start stop" -- ${word}) )
    ;;
  'start')
    compopt -o nospace
    local files=`ls *.launch 2>/dev/null`
    COMPREPLY=( $(compgen -W "$files" -- ${word}) )
    ;;
  'stop')
    compopt -o nospace
    local files=`ls *.launch 2>/dev/null`
    COMPREPLY=( $(compgen -W "$files" -- ${word}) )
    ;;
  *)
    ;;
  esac
}

function _cyber_recorder_complete() {
  COMPREPLY=()
  local word=${COMP_WORDS[COMP_CWORD]}
  local cmd=${COMP_WORDS[COMP_CWORD-1]}
  case $cmd in
  'cyber_recorder')
    COMPREPLY=( $(compgen -W "play info record split recover" -- ${word}) )
    ;;
  'record')
    COMPREPLY=( $(compgen -W "-o -a -c -k -i -m --config --drop-size --min-free-mb -h --help" -- ${word}) )
    ;;
  'info')
    COMPREPLY=( $(compgen -W "-j --json -h --help" -- ${word}) )
    ;;
  'play')
    COMPREPLY=( $(compgen -W "-f -a -c -k -l -r -b -e -s -d -p --clock -h --help" -- ${word}) )
    ;;
  'split')
    COMPREPLY=( $(compgen -W "-f -o -c -k -b -e -h --help" -- ${word}) )
    ;;
  'recover')
    COMPREPLY=( $(compgen -W "-f -o -h --help" -- ${word}) )
    ;;
  *)
    ;;
  esac
}

function _cyber_monitor_complete() {
  COMPREPLY=()
  local word=${COMP_WORDS[COMP_CWORD]}
  local cmd=${COMP_WORDS[COMP_CWORD-1]}
  case $cmd in
  'cyber_monitor')
    COMPREPLY=( $(compgen -W "-h -c" -- ${word}) )
    ;;
  *)
    ;;
  esac
}

function _cyber_channel_complete() {
  COMPREPLY=()
  local word=${COMP_WORDS[COMP_CWORD]}
  local cmd=${COMP_WORDS[COMP_CWORD-1]}
  case $cmd in
  'cyber_channel')
    COMPREPLY=( $(compgen -W "echo list info hz bw type find" -- ${word}) )
    ;;
  'echo')
    COMPREPLY=( $(compgen -W "--once -n --count -r --rate -h --help" -- ${word}) )
    ;;
  'hz'|'bw')
    COMPREPLY=( $(compgen -W "-w --window -h --help" -- ${word}) )
    ;;
  'info')
    COMPREPLY=( $(compgen -W "-a --all -h --help" -- ${word}) )
    ;;
  *)
    ;;
  esac
}

function _cyber_node_complete() {
  COMPREPLY=()
  local word=${COMP_WORDS[COMP_CWORD]}
  local cmd=${COMP_WORDS[COMP_CWORD-1]}
  case $cmd in
  'cyber_node')
    COMPREPLY=( $(compgen -W "list info" -- ${word}) )
    ;;
  *)
    ;;
  esac
}

function _cyber_service_complete() {
  COMPREPLY=()
  local word=${COMP_WORDS[COMP_CWORD]}
  local cmd=${COMP_WORDS[COMP_CWORD-1]}
  case $cmd in
  'cyber_service')
    COMPREPLY=( $(compgen -W "list info" -- ${word}) )
    ;;
  *)
    ;;
  esac
}
function _cyber_diag_complete() {
  COMPREPLY=()
  local word=${COMP_WORDS[COMP_CWORD]}
  COMPREPLY=( $(compgen -W "--check --record-dir --topology --json --strict -h --help" -- ${word}) )
}

complete -F _cyber_launch_complete -o default cyber_launch
complete -F _cyber_diag_complete -o default cyber_diag
complete -F _cyber_monitor_complete -o default cyber_monitor
complete -F _cyber_recorder_complete -o default cyber_recorder
complete -F _cyber_channel_complete -o default cyber_channel
complete -F _cyber_node_complete -o default cyber_node
complete -F _cyber_service_complete -o default cyber_service
