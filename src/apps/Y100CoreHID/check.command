#!/bin/zsh -f
# 仅核对服务、设备与规则，不监听按键。
set -eu
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
cli=/Applications/Karabiner-Elements.app/Contents/Helpers/karabiner_cli
cfg="$HOME/.config/karabiner/karabiner.json"
adapter="/Library/Application Support/org.pqrs/Karabiner-DriverKit-VirtualHIDDevice/Applications/Karabiner-VirtualHIDDevice-Daemon.app"
daemon="/Library/Application Support/Y100 CoreHID/Karabiner-CoreHID-VirtualHIDDevice-Daemon.app"
fail() { print -u2 -- "$1"; exit 1; }
print 'Y100 · Karabiner 17 + CoreHID'
[[ -x "$cli" && -r "$cfg" ]] || fail '找不到 Karabiner 程序或配置。'
codesign --verify --strict -R='identifier "local.y100.Karabiner-CoreHID-Adapter"' "$adapter" || fail '适配器已被其他版本替换，请核对最近的 Karabiner 更新。'
codesign --verify --strict -R='anchor apple generic and identifier "org.pqrs.Karabiner-CoreHID-VirtualHIDDevice-Daemon" and certificate leaf[subject.OU] = "G43BCU2T37"' "$daemon" || fail '官方 CoreHID 服务签名未通过。'
for svc in org.pqrs.service.daemon.Karabiner-VirtualHIDDevice-Daemon-v3 org.pqrs.Karabiner-CoreHID-VirtualHIDDevice-Daemon; do
  launchctl print "system/$svc" | grep -q 'state = running' || fail "服务未运行 $svc"
done
if launchctl print system/local.y100.Karabiner-CoreHID-Adapter >/dev/null 2>&1; then
  fail '发现重复的临时适配器服务。'
fi
print '✓ CoreHID 与 Karabiner 管理的适配器在运行，无临时适配器。'
[[ "$("$cli" --show-current-profile-name)" == 'Windows Keyboard for Mac' ]] || fail '当前配置未选中 Windows Keyboard for Mac。'
jq -e '
  def ids($v;$p): .vendor_id==$v and .product_id==$p and .is_keyboard==true;
  [.profiles[]|select(.selected==true)] as $profiles |
  ($profiles|length)==1 and ($profiles[0] |
  .name=="Windows Keyboard for Mac" and (.simple_modifications // []|length)==0 and
  .virtual_hid_keyboard.keyboard_type_v2=="ansi" and
  (.devices|length)==3 and
  any(.devices[]; .ignore==true and (.identifiers|ids(1452;591))) and
  any(.devices[]; .ignore==true and (.identifiers|ids(9741;4227))) and
  any(.devices[]; .ignore!=true and (.identifiers|ids(6493;8310)) and
    ([.simple_modifications[] | [.from.key_code,.to[0].key_code]] | sort)==
    [["left_command","left_control"],["left_control","left_command"],["right_command","right_control"],["right_control","right_command"]]) and
  (.complex_modifications.rules | length)==10 and
  ([.complex_modifications.rules[].manipulators[]] | length==146 and
    all(.[]; [.conditions[]|select(.type=="device_if")] |
      length==1 and (.[0].identifiers|length==1 and (.[0]|ids(6493;8310))))))
' "$cfg" >/dev/null || fail '配置与安装时不同，请检查设备范围和排除项。'
print '✓ 4 项修饰键交换、10 组共 146 条动作限定在 Y100。已排除鼠标和虚拟键盘。'
"$cli" --list-connected-devices | jq -e '
  any(.[]; .device_identifiers | .vendor_id==6493 and .product_id==8310 and .is_keyboard==true and .is_pointing_device!=true) and
  ([.[]|select(.product=="Karabiner CoreHID VirtualHIDKeyboard" and .device_identifiers.vendor_id==1452 and .device_identifiers.product_id==591)]|length)==1
' >/dev/null || fail '请检查 Y100 连接及虚拟键盘数量。'
"$cli" --show-settings-window-guidance | jq -e '
  .core_service_daemon_state | .virtual_hid_keyboard_ready==true and
  .virtual_hid_device_service_client_connected==true and
  .karabiner_json_parse_error_message=="" and .karabiner_json_permission_error==false and
  .current_process_permission_check_result.iohid_listen_event_allowed and
  .current_process_permission_check_result.accessibility_process_trusted
' >/dev/null || fail 'Karabiner 未就绪，请检查权限和配置。'
print '✓ 检测到 Y100 和一台 CoreHID 虚拟键盘。Karabiner 已连接，配置及权限正常。'
# IOHIDUserDeviceDebugState provides counters only. Ignore other HID services.
function y100_health_snapshot() {
  /usr/sbin/ioreg -d 4 -r -c IOHIDResourceDeviceUserClient -l -w0 | /usr/bin/awk '
    function count(field, value) {
      if (!match(stats, "\"" field "\"=[0-9]+")) return 0
      value = substr(stats,RSTART,RLENGTH)
      sub(/^.*=/,"",value)
      return value+0
    }
    function inspect() {
      if (!target || !serial || !stats) return
      found++
      if (!led || count("SetReportTimeoutCount") || count("SetReportDroppedCount") ||
          count("SetReportCount") > count("SetReportCompletedCount") ||
          !count("HandleReportCount")) errors++
    }
    /^\+-o / {inspect(); target=0; serial=0; led=0; stats=""}
    /"IOHIDUserDeviceDebugState" =/ {stats=$0}
    /"HIDEventServiceProperties" =/ && /"HIDCapsLockLED"="Inhibit"/ {led=1}
    /"Product" = "Karabiner CoreHID VirtualHIDKeyboard"/ {target=1}
    /"SerialNumber" = "pqrs.org:Karabiner-CoreHID-VirtualHIDKeyboard"/ {serial=1}
    END {inspect(); exit !(found==1 && !errors)}
  '
}
if ! y100_health_snapshot; then
  sleep 0.3
  y100_health_snapshot || fail '请检查虚拟键盘的指示灯设置、设备和报告状态。如无法打字，请双击恢复原生输入工具。'
fi
print '✓ 虚拟键盘已设置指示灯写入限制，输入报告已送达，未发现超时或未完成的写入。'
print '本次检查不采集按键。需要实测时可打开 Y100 中英文切换测试。'
