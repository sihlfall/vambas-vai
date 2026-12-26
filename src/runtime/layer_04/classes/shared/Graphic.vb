
' A Line or Shape is drawn on its container. It has no window and no events. The
' numbers are those of enum UiShapeOption.
Private Const VambasBorderStyle = 0, VambasBorderWidth = 1, VambasBorderColor = 2, VambasDrawMode = 3
Private Const VambasShape = 4, VambasBackStyle = 5, VambasBackColor = 6, VambasFillStyle = 7, VambasFillColor = 8

Public Property Get BorderStyle() As Integer
    BorderStyle = VambasGet(VambasBorderStyle)
End Property
Public Property Let BorderStyle(ByVal value As Integer)
    VambasSet VambasBorderStyle, value
End Property
Public Property Get BorderWidth() As Integer
    BorderWidth = VambasGet(VambasBorderWidth)
End Property
Public Property Let BorderWidth(ByVal value As Integer)
    VambasSet VambasBorderWidth, value
End Property
Public Property Get BorderColor() As Long
    BorderColor = VambasGet(VambasBorderColor)
End Property
Public Property Let BorderColor(ByVal value As Long)
    VambasSet VambasBorderColor, value
End Property
Public Property Get DrawMode() As Integer
    DrawMode = VambasGet(VambasDrawMode)
End Property
Public Property Let DrawMode(ByVal value As Integer)
    VambasSet VambasDrawMode, value
End Property

Private Function VambasGet(ByVal which As Integer) As Long
Attribute VambasGet.VB_Vambas_Native = True
End Function
Private Sub VambasSet(ByVal which As Integer, ByVal value As Long)
Attribute VambasSet.VB_Vambas_Native = True
End Sub

Private Property Get Control_Enabled() As Boolean
    VBA.Err.Raise 438
End Property
Private Property Let Control_Enabled(ByVal value As Boolean)
    VBA.Err.Raise 438
End Property
