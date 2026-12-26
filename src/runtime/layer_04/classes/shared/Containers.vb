
' Controls that a designer file places inside this control.
Friend Function AddPictureBox() As VB.PictureBox
    Dim child As New VB.PictureBox
    AttachChild child
    Set AddPictureBox = child
End Function
Friend Sub AttachChild(ByVal child As Object)
Attribute AttachChild.VB_Vambas_Native = True
End Sub
' Whether controls other than those of its own UserControl are inside.
Friend Function VambasHoldsControls() As Boolean
Attribute VambasHoldsControls.VB_Vambas_Native = True
End Function
