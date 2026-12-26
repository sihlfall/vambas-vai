Public Function Point(ByVal X As Single, ByVal Y As Single) As Long
End Function
Public Sub Cls()
End Sub
' The numbers of the properties are those of UiDrawingField in ui_drawing.h.
Private Function VambasDrawing(ByVal field As Integer) As Double
Attribute VambasDrawing.VB_Vambas_Native = True
End Function
Private Sub VambasSetDrawing(ByVal field As Integer, ByVal value As Double)
Attribute VambasSetDrawing.VB_Vambas_Native = True
End Sub
' The statements Line, PSet, Circle and Scale call this. See lowering/graphics.go.
Public Sub VambasDraw(ByVal method As Integer, ByVal flags As Integer, ByVal X1 As Single, ByVal Y1 As Single, ByVal X2 As Single, ByVal Y2 As Single, ByVal color As Long, ByVal startAngle As Single, ByVal endAngle As Single, ByVal aspect As Single)
Attribute VambasDraw.VB_Vambas_Native = True
End Sub
Public Property Get FontTransparent() As Boolean
    FontTransparent = VambasDrawing(12)
End Property
Public Property Let FontTransparent(ByVal value As Boolean)
    VambasSetDrawing 12, value
End Property
Public Sub PaintPicture(ByVal Picture As Object, ByVal X1 As Single, ByVal Y1 As Single, Optional ByVal Width1 As Variant, Optional ByVal Height1 As Variant, Optional ByVal X2 As Variant, Optional ByVal Y2 As Variant, Optional ByVal Width2 As Variant, Optional ByVal Height2 As Variant, Optional ByVal Opcode As Variant)
End Sub
Public Function TextWidth(ByVal Str As String) As Single
End Function
Public Function TextHeight(ByVal Str As String) As Single
End Function
' Print calls this for each item. The kinds are those of UiPrintKind in ui_drawing.h.
' Print without items; the lowering of a Print with items calls VambasPrint.
Public Sub [Print]()
    VambasPrint 4, Empty
End Sub
Public Sub VambasPrint(ByVal kind As Integer, ByVal value As Variant)
Attribute VambasPrint.VB_Vambas_Native = True
End Sub
