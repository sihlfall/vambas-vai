Option Explicit
Public Event Resize()
Public Property Get hWnd() As LongPtr
End Property
Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal Value As String)
End Property
Public Sub Move(ByVal Left As Single, Optional ByVal Top As Variant, Optional ByVal Width As Variant, Optional ByVal Height As Variant)
End Sub
Public Sub Show()
End Sub
Public Sub Hide()
End Sub
