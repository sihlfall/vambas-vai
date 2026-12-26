Option Explicit
Private systemClipboard As New VB.ClipboardObject

Public Property Get Clipboard() As VB.ClipboardObject
    Set Clipboard = systemClipboard
End Property
