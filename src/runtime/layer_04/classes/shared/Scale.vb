Public Property Get ScaleMode() As Integer
    ScaleMode = VambasDrawing(7)
End Property
Public Property Let ScaleMode(ByVal value As Integer)
    VambasSetDrawing 7, value
End Property
Public Property Get ScaleLeft() As Single
    ScaleLeft = VambasDrawing(8)
End Property
Public Property Let ScaleLeft(ByVal value As Single)
    VambasSetDrawing 8, value
End Property
Public Property Get ScaleTop() As Single
    ScaleTop = VambasDrawing(9)
End Property
Public Property Let ScaleTop(ByVal value As Single)
    VambasSetDrawing 9, value
End Property
Public Property Get ScaleWidth() As Single
    ScaleWidth = VambasDrawing(10)
End Property
Public Property Let ScaleWidth(ByVal value As Single)
    VambasSetDrawing 10, value
End Property
Public Property Get ScaleHeight() As Single
    ScaleHeight = VambasDrawing(11)
End Property
Public Property Let ScaleHeight(ByVal value As Single)
    VambasSetDrawing 11, value
End Property
Public Function ScaleX(ByVal Width As Single, Optional ByVal FromScale As Variant, Optional ByVal ToScale As Variant) As Single
    ScaleX = VambasScale(Width, FromScale, ToScale, False)
End Function
Public Function ScaleY(ByVal Height As Single, Optional ByVal FromScale As Variant, Optional ByVal ToScale As Variant) As Single
    ScaleY = VambasScale(Height, FromScale, ToScale, True)
End Function
Private Function VambasScale(ByVal distance As Single, ByVal fromScale As Variant, ByVal toScale As Variant, ByVal vertical As Boolean) As Single
    Dim source As Long, target As Long
    source = 8
    target = &H80000000 ' The current scale, whatever ScaleMode says.
    If VBA.IsMissing(fromScale) Then
        If Not VBA.IsMissing(toScale) Then VBA.Err.Raise 448
    Else
        source = VBA.CLng(fromScale)
        If Not VBA.IsMissing(toScale) Then target = VBA.CLng(toScale)
    End If
    VambasScale = VambasScaleDistance(distance, source, target, vertical)
End Function
Friend Function VambasScaleDistance(ByVal distance As Single, ByVal fromScale As Long, ByVal toScale As Long, ByVal vertical As Boolean) As Single
Attribute VambasScaleDistance.VB_Vambas_Native = True
End Function
