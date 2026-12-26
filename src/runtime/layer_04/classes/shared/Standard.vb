Private Function VambasGet(ByVal which As Integer) As Long
Attribute VambasGet.VB_Vambas_Native = True
End Function
Private Sub VambasSet(ByVal which As Integer, ByVal value As Long)
Attribute VambasSet.VB_Vambas_Native = True
End Sub
' Sets what VB6 only reads from the designer file.
Private Sub VambasDesign(ByVal which As Integer, ByVal value As Long)
Attribute VambasDesign.VB_Vambas_Native = True
End Sub
Private Sub VambasReadOnly(ByVal member As String)
    VambasCheck
    VBA.Err.Raise 382, , "'" & member & "' property cannot be set at run time"
End Sub

Public Property Get TabStop() As Boolean
End Property
Public Property Let TabStop(ByVal value As Boolean)
End Property
Public Sub SetFocus()
End Sub
