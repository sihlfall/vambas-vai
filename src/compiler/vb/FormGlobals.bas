Option Explicit
Private VambasForms As New VB.FormsCollection
Private VambasScreen As New VB.ScreenInfo
Public Property Get Forms() As VB.FormsCollection
Set Forms = VambasForms
End Property
Public Property Get Screen() As VB.ScreenInfo
Set Screen = VambasScreen
End Property

' Load and Unload of anything but a variable of a form's class.
Public Sub VambasLoadObject(ByVal target As Object)
ChangeObject target, True
End Sub
Public Sub VambasUnloadObject(ByVal target As Object)
ChangeObject target, False
End Sub

Private Sub ChangeObject(ByVal target As Object, ByVal loading As Boolean)
Dim instance As VB.Form, hooks As VB.VambasFormHooks
If target Is Nothing Then VBA.Err.Raise 91
If TypeOf target Is VB.Form Then
 Set instance = target
 If loading Then
  instance.VambasLoad
 Else
  instance.VambasUnload
 End If
 Exit Sub
End If
If VambasChangeHostElement(target, loading) Then Exit Sub
For Each instance In VambasForms
 Set hooks = instance
 If hooks.ChangeElement(target, loading) Then Exit Sub
Next
VBA.Err.Raise 361, , "Can't load or unload this object"
End Sub
