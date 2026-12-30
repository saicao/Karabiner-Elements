#!/bin/zsh -f
# Mouse-accessible escape hatch. The existing Windows profile stays intact.
set -eu
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
cli=/Applications/Karabiner-Elements.app/Contents/Helpers/karabiner_cli
file="$HOME/.config/karabiner/karabiner.json"
if ! [[ -x "$cli" && -f "$file" ]] || ! jq -e '
  [.profiles[]|select(.name=="Default profile")] as $default |
  ($default|length)==1 and
  ($default[0]|((.devices//[])|length)==0 and
    ((.simple_modifications//[])|length)==0 and
    ((.complex_modifications.rules//[])|length)==0) and
  any(.profiles[]; .selected==true and (.name=="Windows Keyboard for Mac" or .name=="Default profile"))
' "$file" >/dev/null; then
  print '当前配置与预期不同，未修改。请在 Karabiner 菜单里选择空白配置。'
  exit 1
fi
"$cli" --select-profile 'Default profile'
sleep 1
[[ "$("$cli" --show-current-profile-name)" == 'Default profile' ]] || exit 1
print '已切换到空白配置，Windows 规则已保留。可在 Karabiner 菜单中重新选择 Windows Keyboard for Mac。'
