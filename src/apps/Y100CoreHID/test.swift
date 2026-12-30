import AppKit
import Foundation
// Only a local window receives events. No global event tap, accessibility
// privileges or system pasteboard access. Never record text or event streams.
let app = NSApplication.shared
app.setActivationPolicy(.regular)
let w = NSWindow(contentRect: NSRect(x:0,y:0,width:565,height:332), styleMask:[.titled,.closable,.miniaturizable], backing:.buffered, defer:false)
w.title = "Y100  ·  Windows 快捷键验证"
w.isReleasedWhenClosed = false
w.level = .floating
w.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]
w.center()
if let b=(NSScreen.screens.first(where:{ NSMouseInRect(NSEvent.mouseLocation, $0.frame, false) }) ?? NSScreen.main)?.visibleFrame {
    w.setFrameOrigin(NSPoint(x:b.midX-w.frame.width/2, y:b.midY-w.frame.height/2))
}
func text(_ title: String, _ y:CGFloat, _ size:CGFloat, _ weight:NSFont.Weight, _ color:NSColor = .labelColor)->NSTextField {
 let t=NSTextField(labelWithString:title)
 t.frame=NSRect(x:30,y:y,width:510,height:32)
 t.font = .systemFont(ofSize:size,weight:weight)
 t.textColor=color
 w.contentView?.addSubview(t)
 return t
}
let title=text("用 Y100 依次按下这四组快捷键",266,23,.semibold)
let subtitle=text("请保持此窗口处于前台。测试只检查下列组合，不会更改剪贴板。",229,14,.regular,.secondaryLabelColor)
let rows = ["Ctrl + A     全选","Ctrl + C     复制","Ctrl + V     粘贴","Ctrl + ←     向左移动一个单词"]
let codes:[UInt16] = [0,8,9,123]
let targets=["⌘A","⌘C","⌘V","⌥←"]
var labels = rows.enumerated().map{ text("○    "+$0.element,183-CGFloat($0.offset*41),17,.medium) }
let status=text("按 Esc 结束测试。",3,13,.regular,.secondaryLabelColor)
var passed=Set<Int>()
func log(_ s:String) { print(s);fflush(stdout) }
var closing=false
let localMonitor=NSEvent.addLocalMonitorForEvents(matching:[.keyDown]) { ev in
 guard w.isKeyWindow, app.isActive else {return ev}
 if ev.keyCode == 53 {app.terminate(nil);return nil}
 if ev.isARepeat { return nil }
 guard let i=codes.firstIndex(of:ev.keyCode) else{return ev}
 let mods=ev.modifierFlags.intersection([.control,.command,.option,.shift])
 if mods == (i==3 ? .option:.command) {
    if passed.insert(i).inserted {
        labels[i].stringValue="✓    "+rows[i]+"     →     "+targets[i]
        labels[i].textColor = .systemGreen
        log("matched_\(i)=1")
    }
 } else if mods == .control && !passed.contains(i) {
    labels[i].textColor = .systemOrange
    labels[i].stringValue="!    "+rows[i]+"     仍收到 Control"
    log("unconverted_\(i)=1")
 } else { return ev }
 if passed.count==4 && !closing {
    title.stringValue="四组快捷键均已通过"
    status.stringValue="测试完成，窗口将在 4 秒后自动关闭。"
    closing=true
    log("result=PASS")
    DispatchQueue.main.asyncAfter(deadline:.now()+4){app.terminate(nil)}
 }
 return nil
}
let close=NotificationCenter.default.addObserver(forName:NSWindow.willCloseNotification,object:w,queue:.main) {_ in app.terminate(nil)}
w.makeKeyAndOrderFront(nil)
app.activate(ignoringOtherApps:true)
w.orderFrontRegardless()
DispatchQueue.main.asyncAfter(deadline:.now()+0.45) {
 app.activate(ignoringOtherApps:true)
 w.makeKeyAndOrderFront(nil)
 w.orderFrontRegardless()
 log("visible=\(w.isVisible) key=\(w.isKeyWindow) active=\(app.isActive)")
}
log("test_window=ready")
DispatchQueue.main.asyncAfter(deadline:.now()+300){log("window_timeout");app.terminate(nil)}
app.run()
