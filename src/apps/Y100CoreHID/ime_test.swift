import AppKit
import Foundation
import Carbon

// Local verification only. No event taps, clipboard access, files, or text logs.
let app = NSApplication.shared
app.setActivationPolicy(.regular)
let w = NSWindow(contentRect: NSRect(x:0,y:0,width:600,height:398),styleMask:[.titled,.closable,.miniaturizable],backing:.buffered,defer:false)
w.title="Y100 · 中英文切换测试"
w.isReleasedWhenClosed=false
w.level = .floating
w.collectionBehavior = [.canJoinAllSpaces,.fullScreenAuxiliary]
w.center()
if let b=(NSScreen.screens.first(where:{NSMouseInRect(NSEvent.mouseLocation,$0.frame,false)}) ?? NSScreen.main)?.visibleFrame {
 w.setFrameOrigin(NSPoint(x:b.midX-w.frame.width/2,y:b.midY-w.frame.height/2))
}
func label(_ message:String,_ y:CGFloat,_ size:CGFloat,_ weight:NSFont.Weight = .regular) -> NSTextField {
 let t=NSTextField(labelWithString:message)
 t.frame=NSRect(x:26,y:y,width:550,height:31)
 t.font = .systemFont(ofSize:size,weight:weight)
 w.contentView?.addSubview(t)
 return t
}
func mark(_ s:String) {print(s);fflush(stdout)}
let title=label("用鼠标在菜单栏里切换输入法",337,23,.semibold)
let line1=label("①  选简体拼音，输入「你好」并选词上屏。",288,16)
let line2=label("②  切到 ABC，接着输入 abc。",254,16)
let line3=label("③  在这个窗口按 Ctrl + A，检查全选。",220,16)
let panel=NSScrollView(frame:NSRect(x:26,y:109,width:548,height:101))
panel.borderType = .bezelBorder
let field=NSTextView(frame:panel.contentView.bounds)
field.font = .systemFont(ofSize:26)
field.isRichText=false
field.isAutomaticSpellingCorrectionEnabled=false
field.textContainerInset=NSSize(width:10,height:12)
field.isVerticallyResizable=true
field.autoresizingMask=[.width]
field.textContainer?.widthTracksTextView=true
panel.documentView=field
w.contentView?.addSubview(panel)
let help=label("只检测此窗口的三项结果，不保存输入内容。",63,14)
help.textColor = .secondaryLabelColor
let current=label("当前输入法",12,14)
current.frame.size.width=335
func source()->String {
 guard let input=TISCopyCurrentKeyboardInputSource()?.takeRetainedValue(),
 let ref=TISGetInputSourceProperty(input,kTISPropertyInputSourceID) else{return ""}
 return Unmanaged<CFString>.fromOpaque(ref).takeUnretainedValue() as String
}
var chinese=false, latin=false, shortcut=false, ended=false
func complete(){
 if chinese && latin && shortcut && !ended{
  ended=true
  title.stringValue="三项通过，测试将在 3 秒后关闭"
  mark("ime_test=PASS")
  DispatchQueue.main.asyncAfter(deadline:.now()+3){app.terminate(nil)}
 }
}
class Controls:NSObject,NSTextViewDelegate{
 @objc func native(){
  let p=Process()
  p.executableURL=URL(fileURLWithPath:"/Applications/Karabiner-Elements.app/Contents/Helpers/karabiner_cli")
  p.arguments=["--select-profile","Default profile"]
  do {
   try p.run()
   p.waitUntilExit()
   if p.terminationStatus==0 {
    mark("native_requested=1")
    app.terminate(nil)
   } else {help.stringValue="切换失败，请用 Karabiner 菜单选择 Default profile。"}
  } catch {help.stringValue="请用 Karabiner 菜单选择 Default profile。"}
 }
 func textDidChange(_ note:Notification){
   if field.hasMarkedText(){return}
   let s=source()
   if !chinese && s.hasPrefix("com.apple.inputmethod.SCIM") && field.string.contains("你好"){
    chinese=true
    line1.stringValue="✓  简体拼音已上屏"
    line1.textColor = .systemGreen
    mark("chinese=1")
   }
   if chinese && !latin && s=="com.apple.keylayout.ABC" && field.string.lowercased().contains("abc"){
    latin=true
    line2.stringValue="✓  已切回 ABC 并收到字母"
    line2.textColor = .systemGreen
    mark("abc_after_chinese=1")
   }
   complete()
 }
}
let controls=Controls()
field.delegate=controls
let button=NSButton(title:"如输入失灵，恢复原生键盘", target:controls, action:#selector(Controls.native))
button.frame=NSRect(x:350,y:10,width:225,height:37)
w.contentView?.addSubview(button)
let local=NSEvent.addLocalMonitorForEvents(matching:.keyDown){ ev in
 if w.isKeyWindow && app.isActive && ev.keyCode==0 && ev.modifierFlags.intersection([.command,.control,.option,.shift]) == .command && latin && !shortcut {
  shortcut=true
  field.selectAll(nil)
  line3.stringValue="✓  Ctrl + A 已转换为 ⌘A"
  line3.textColor = .systemGreen
  mark("ctrl_a_after_switch=1")
  complete()
  return nil
 }
 if ev.keyCode==53 && !field.hasMarkedText(){app.terminate(nil)}
 return ev
}
let timer=Timer.scheduledTimer(withTimeInterval:0.4,repeats:true){_ in
 let s=source()
 current.stringValue="当前输入法  "+(s.hasPrefix("com.apple.inputmethod.SCIM") ? "简体拼音" : s=="com.apple.keylayout.ABC" ? "ABC" : "其他")
}
let closed=NotificationCenter.default.addObserver(forName:NSWindow.willCloseNotification,object:w,queue:.main){_ in app.terminate(nil)}
app.activate(ignoringOtherApps:true)
w.makeKeyAndOrderFront(nil)
w.makeFirstResponder(field)
w.orderFrontRegardless()
DispatchQueue.main.asyncAfter(deadline:.now()+0.4){
 app.activate(ignoringOtherApps:true)
 w.makeKeyAndOrderFront(nil)
 w.makeFirstResponder(field)
 mark("test_ready=\(w.isKeyWindow)")
}
DispatchQueue.main.asyncAfter(deadline:.now()+300){mark("timeout=1");app.terminate(nil)}
app.run()
