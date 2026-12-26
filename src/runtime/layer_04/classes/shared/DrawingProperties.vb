Public Property Get CurrentX() As Single
    CurrentX = VambasDrawing(0)
End Property
Public Property Let CurrentX(ByVal value As Single)
    VambasSetDrawing 0, value
End Property
Public Property Get CurrentY() As Single
    CurrentY = VambasDrawing(1)
End Property
Public Property Let CurrentY(ByVal value As Single)
    VambasSetDrawing 1, value
End Property
Public Property Get DrawWidth() As Integer
    DrawWidth = VambasDrawing(2)
End Property
Public Property Let DrawWidth(ByVal value As Integer)
    VambasSetDrawing 2, value
End Property
Public Property Get DrawStyle() As Integer
    DrawStyle = VambasDrawing(3)
End Property
Public Property Let DrawStyle(ByVal value As Integer)
    VambasSetDrawing 3, value
End Property
Public Property Get DrawMode() As Integer
    DrawMode = VambasDrawing(4)
End Property
Public Property Let DrawMode(ByVal value As Integer)
    VambasSetDrawing 4, value
End Property
Public Property Get FillStyle() As Integer
    FillStyle = VambasDrawing(5)
End Property
Public Property Let FillStyle(ByVal value As Integer)
    VambasSetDrawing 5, value
End Property
Public Property Get FillColor() As Long
    FillColor = VambasDrawing(6)
End Property
Public Property Let FillColor(ByVal value As Long)
    VambasSetDrawing 6, value
End Property
