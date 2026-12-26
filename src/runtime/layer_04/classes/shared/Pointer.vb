
' The class declares VambasEmptyMouseIcon.
Public Property Get MousePointer() As Integer
End Property
Public Property Let MousePointer(ByVal value As Integer)
End Property
Public Property Get MouseIcon() As Object
    Set MouseIcon = VambasMouseIcon()
    If MouseIcon Is Nothing Then
        If VambasEmptyMouseIcon Is Nothing Then Set VambasEmptyMouseIcon = New VB.StdPicture
        Set MouseIcon = VambasEmptyMouseIcon
    End If
End Property
Private Function VambasMouseIcon() As Object
Attribute VambasMouseIcon.VB_Vambas_Native = True
End Function
Public Property Set MouseIcon(ByVal value As Object)
End Property
Public Property Let MouseIcon(ByVal value As Object)
    Set MouseIcon = value
End Property
