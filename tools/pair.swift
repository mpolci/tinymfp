import AppKit
let app = NSApplication.shared
app.setActivationPolicy(.accessory)
let box = NSAlert()
box.messageText = "TinyMFP firmware update"
box.informativeText = "Enter the eight-digit web PIN shown on the display. Future updates will use your local OTA key. The PIN is not saved."
box.addButton(withTitle: "Install update")
box.addButton(withTitle: "Cancel")
let field = NSSecureTextField(frame: NSRect(x:0,y:0,width:260,height:26))
box.accessoryView = field
box.window.initialFirstResponder = field
app.activate(ignoringOtherApps: true)
if box.runModal() == .alertFirstButtonReturn { print(field.stringValue) }
