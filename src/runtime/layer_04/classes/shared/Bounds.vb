
' Bounds are in the units of the container.
Public Property Get Left() As Single
End Property
Public Property Let Left(ByVal value As Single)
End Property
Public Property Get Top() As Single
End Property
Public Property Let Top(ByVal value As Single)
End Property
Public Property Get Width() As Single
End Property
Public Property Let Width(ByVal value As Single)
End Property
Public Property Get Height() As Single
End Property
Public Property Let Height(ByVal value As Single)
End Property
Public Sub Move(ByVal Left As Single, Optional ByVal Top As Variant, Optional ByVal Width As Variant, Optional ByVal Height As Variant)
    Dim y As Single, cx As Single, cy As Single, count As Integer
    count = 1
    If Not VBA.IsMissing(Top) Then count = 2
    If Not VBA.IsMissing(Width) Then
        If count <> 2 Then VBA.Err.Raise 448
        count = 3
    End If
    If Not VBA.IsMissing(Height) Then
        If count <> 3 Then VBA.Err.Raise 448
        count = 4
    End If
    If count >= 2 Then y = VBA.CSng(Top)
    If count >= 3 Then cx = VBA.CSng(Width)
    If count >= 4 Then cy = VBA.CSng(Height)
    VambasPlace Left, y, cx, cy, count
End Sub
Private Sub VambasPlace(ByVal Left As Single, ByVal Top As Single, ByVal Width As Single, ByVal Height As Single, ByVal count As Integer)
Attribute VambasPlace.VB_Vambas_Native = True
End Sub
' Designer files store twips. The fields are Left, Top, Width and Height.
Friend Sub VambasLoadBound(ByVal field As Integer, ByVal twips As Single)
Attribute VambasLoadBound.VB_Vambas_Native = True
End Sub
