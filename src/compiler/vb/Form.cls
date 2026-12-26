Option Explicit
Public Event Resize()
Public Property Get Name() As String
End Property
Public Property Get Controls() As VB.ControlsCollection
End Property
Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal value As String)
End Property
Public Property Get Enabled() As Boolean
End Property
Public Property Let Enabled(ByVal value As Boolean)
End Property
Public Property Get Visible() As Boolean
End Property
Public Property Let Visible(ByVal value As Boolean)
End Property
Public Property Get Left() As Long
End Property
Public Property Let Left(ByVal value As Long)
End Property
Public Property Get Top() As Long
End Property
Public Property Let Top(ByVal value As Long)
End Property
Public Property Get Width() As Long
End Property
Public Property Let Width(ByVal value As Long)
End Property
Public Property Get Height() As Long
End Property
Public Property Let Height(ByVal value As Long)
End Property
Public Sub Move(ByVal Left As Single, Optional ByVal Top As Variant, Optional ByVal Width As Variant, Optional ByVal Height As Variant)
End Sub
Public Property Get ClientWidth() As Long
End Property
Public Property Let ClientWidth(ByVal value As Long)
End Property
Public Property Get ClientHeight() As Long
End Property
Public Property Let ClientHeight(ByVal value As Long)
End Property
Public Property Get hWnd() As LongPtr
End Property
Public Property Get hDC() As LongPtr
End Property
Public Property Get ScaleMode() As Integer
End Property
Public Property Let ScaleMode(ByVal value As Integer)
End Property
Public Function ScaleY(ByVal Height As Single, Optional ByVal FromScale As Variant, Optional ByVal ToScale As Variant) As Single
End Function
Public Property Get ScaleWidth() As Single
End Property
Public Property Let ScaleWidth(ByVal value As Single)
End Property
Public Property Get ScaleHeight() As Single
End Property
Public Property Let ScaleHeight(ByVal value As Single)
End Property
Public Property Get CurrentX() As Single
End Property
Public Property Let CurrentX(ByVal value As Single)
End Property
Public Property Get CurrentY() As Single
End Property
Public Property Let CurrentY(ByVal value As Single)
End Property
Public Property Get DrawWidth() As Integer
End Property
Public Property Let DrawWidth(ByVal value As Integer)
End Property
Public Property Get DrawStyle() As Integer
End Property
Public Property Let DrawStyle(ByVal value As Integer)
End Property
Public Property Get DrawMode() As Integer
End Property
Public Property Let DrawMode(ByVal value As Integer)
End Property
Public Property Get FillStyle() As Integer
End Property
Public Property Let FillStyle(ByVal value As Integer)
End Property
Public Property Get FillColor() As Long
End Property
Public Property Let FillColor(ByVal value As Long)
End Property
Public Property Get ForeColor() As Long
End Property
Public Property Let ForeColor(ByVal value As Long)
End Property
Public Property Get ScaleLeft() As Single
End Property
Public Property Let ScaleLeft(ByVal value As Single)
End Property
Public Property Get ScaleTop() As Single
End Property
Public Property Let ScaleTop(ByVal value As Single)
End Property
Public Function Point(ByVal X As Single, ByVal Y As Single) As Long
End Function
Public Sub Cls()
End Sub
Public Sub VambasDraw(ByVal method As Integer, ByVal flags As Integer, ByVal X1 As Single, ByVal Y1 As Single, ByVal X2 As Single, ByVal Y2 As Single, ByVal color As Long, ByVal startAngle As Single, ByVal endAngle As Single, ByVal aspect As Single)
End Sub
Public Property Get AutoRedraw() As Boolean
End Property
Public Property Let AutoRedraw(ByVal value As Boolean)
End Property
Public Property Get Appearance() As Integer
End Property
Public Property Get ShowInTaskbar() As Boolean
End Property
Public Property Let ShowInTaskbar(ByVal value As Boolean)
End Property
Public Property Get Moveable() As Boolean
End Property
Public Property Let Moveable(ByVal value As Boolean)
End Property
Public Property Get ControlBox() As Boolean
End Property
Public Property Let ControlBox(ByVal value As Boolean)
End Property
Public Property Get ClipControls() As Boolean
End Property
Public Property Let ClipControls(ByVal value As Boolean)
End Property
Public Property Get NegotiateMenus() As Boolean
End Property
Public Property Let NegotiateMenus(ByVal value As Boolean)
End Property
Public Property Get HasDC() As Boolean
End Property
Public Property Get BorderStyle() As Integer
End Property
Public Property Let BorderStyle(ByVal value As Integer)
End Property
Public Property Get WindowState() As Integer
End Property
Public Property Let WindowState(ByVal value As Integer)
End Property
Public Property Get OLEDropMode() As Integer
End Property
Public Property Let OLEDropMode(ByVal value As Integer)
End Property
Public Property Get Image() As VB.StdPicture
End Property
Public Property Get Picture() As VB.StdPicture
End Property
Public Property Set Picture(ByVal value As VB.StdPicture)
End Property
Public Property Let Picture(ByVal value As VB.StdPicture)
End Property
Public Property Get Icon() As VB.StdPicture
End Property
Public Property Set Icon(ByVal value As VB.StdPicture)
End Property
Public Property Let Icon(ByVal value As VB.StdPicture)
End Property
Public Property Get MousePointer() As Integer
End Property
Public Property Let MousePointer(ByVal value As Integer)
End Property
Public Property Get MouseIcon() As Object
End Property
Public Property Set MouseIcon(ByVal value As Object)
End Property
Public Property Let MouseIcon(ByVal value As Object)
End Property
Public Sub Show(Optional ByVal modal As Integer = 0, Optional ByVal OwnerForm As VB.Form = Nothing)
End Sub
Public Sub Hide()
End Sub
Public Sub Refresh()
End Sub
Public Sub VambasLoad()
End Sub
Public Function VambasUnload(Optional ByVal mode As Integer = 1) As Boolean
End Function
Public Property Get Count() As Integer
End Property
Public Function ScaleX(ByVal Width As Single, Optional ByVal FromScale As Variant, Optional ByVal ToScale As Variant) As Single
End Function
Public Property Get BackColor() As Long
End Property
Public Property Let BackColor(ByVal value As Long)
End Property
Public Property Get FontName() As String
End Property
Public Property Let FontName(ByVal value As String)
End Property
Public Property Get FontSize() As Single
End Property
Public Property Let FontSize(ByVal value As Single)
End Property
Public Property Get FontBold() As Boolean
End Property
Public Property Let FontBold(ByVal value As Boolean)
End Property
Public Property Get FontItalic() As Boolean
End Property
Public Property Let FontItalic(ByVal value As Boolean)
End Property
Public Property Get FontUnderline() As Boolean
End Property
Public Property Let FontUnderline(ByVal value As Boolean)
End Property
Public Property Get FontStrikethru() As Boolean
End Property
Public Property Let FontStrikethru(ByVal value As Boolean)
End Property
Public Property Get FontTransparent() As Boolean
End Property
Public Property Let FontTransparent(ByVal value As Boolean)
End Property
Public Property Get Font() As VB.StdFont
End Property
Public Property Set Font(ByVal value As Object)
End Property
Public Sub PaintPicture(ByVal Picture As Object, ByVal X1 As Single, ByVal Y1 As Single, Optional ByVal Width1 As Variant, Optional ByVal Height1 As Variant, Optional ByVal X2 As Variant, Optional ByVal Y2 As Variant, Optional ByVal Width2 As Variant, Optional ByVal Height2 As Variant, Optional ByVal Opcode As Variant)
End Sub
Public Function TextWidth(ByVal Str As String) As Single
End Function
Public Function TextHeight(ByVal Str As String) As Single
End Function
Public Sub [Print]()
End Sub
Public Sub VambasPrint(ByVal kind As Integer, ByVal value As Variant)
End Sub
