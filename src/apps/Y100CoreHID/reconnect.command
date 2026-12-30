#!/bin/zsh -f
# Resume the same adapter after a series of timeouts. Unready devices stay native.
set -eu
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
cli=/Applications/Karabiner-Elements.app/Contents/Helpers/karabiner_cli
file="$HOME/.config/karabiner/karabiner.json"
app="/Library/Application Support/org.pqrs/Karabiner-DriverKit-VirtualHIDDevice/Applications/Karabiner-VirtualHIDDevice-Daemon.app"
test -x "$cli"
codesign --verify --strict -R='identifier "local.y100.Karabiner-CoreHID-Adapter"' "$app"
jq -e '
  ([.profiles[] | select(.name=="Default profile")]|length)==1 and
  ([.profiles[] | select(.name=="Windows Keyboard for Mac")]|length)==1 and
  any(.profiles[]; .selected==true and (.name=="Default profile" or .name=="Windows Keyboard for Mac")) and
  any(.profiles[]; .name=="Windows Keyboard for Mac" and
      any(.devices[]; .ignore==true and .identifiers.vendor_id==1452 and .identifiers.product_id==591 and .identifiers.is_keyboard==true) and
      any(.devices[]; .ignore==true and .identifiers.vendor_id==9741 and .identifiers.product_id==4227 and .identifiers.is_keyboard==true))
' "$file" >/dev/null || { print '配置已更改，未切换。'; exit 1; }
print '正在重新连接 Y100。请先松开按键。'
sleep 1
"$cli" --select-profile 'Default profile'
sleep 2
"$cli" --select-profile 'Windows Keyboard for Mac'
for i in {1..20}; do
  sleep 1
  if "$cli" --show-settings-window-guidance | jq -e '.core_service_daemon_state.virtual_hid_keyboard_ready==true' >/dev/null; then
    print 'CoreHID 已就绪。'
    exit 0
  fi
done
"$cli" --select-profile 'Default profile'
print '重连未成功，已恢复原生输入。'
exit 1
