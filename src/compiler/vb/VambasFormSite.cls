' Load/unload state machine shared by all native forms. Each form owns one
' site; the site owns a compiled VB.NativeForm. The native form can borrow
' its designer owner until reset or close. It never retains the owner.
' The compiled form subscribes to the native form's ordinary events.
' See runtime/FORMS.md. Not an application API.
Option Explicit
Private Const OwnerUnloadMode As Integer = 5
Private Const LoadEvent As Integer = 0
Private Const QueryUnloadEvent As Integer = 1
Private Const UnloadEvent As Integer = 2
Private Native As VB.NativeForm
Private Loaded As Boolean
Private Loading As Boolean
Private Unloading As Boolean

' The native form while loaded, otherwise Nothing.
Public Property Get NativeForm() As VB.NativeForm
Set NativeForm = Native
End Property

' Creates the native form and controls, then invokes Form_Load. A failure
' rolls back partial construction, preserves Err and permits a retry.
Public Sub LoadForm(ByVal form As VambasFormHooks)
If Loaded Or Loading Or Unloading Then Exit Sub
Loading = True
On Error GoTo failed
Set Native = New VB.NativeForm
form.CreateControls Native
Native.VambasFinishLayout
Loaded = True
Loading = False
VB.Forms.VambasRegister form
Dim unused As Integer
FireLifecycle form, LoadEvent, unused, 0
Exit Sub
failed:
Dim number As Long, origin As String, description As String, help As String, context As Long
number = VBA.Err.Number: origin = VBA.Err.Source: description = VBA.Err.Description: help = VBA.Err.HelpFile: context = VBA.Err.HelpContext
Reset form
Loading = False
VBA.Err.Raise number, origin, description, help, context
End Sub

' Runs QueryUnload, then Unload unless canceled. Returns True when the form
' is (now) unloaded; reentrant calls and cancellation return False.
Public Function UnloadForm(ByVal form As VambasFormHooks, ByVal mode As Integer) As Boolean
If Unloading Or Loading Then Exit Function
If Not Loaded Then
 UnloadForm = True
 Exit Function
End If
On Error GoTo failed
Dim pending As New VBA.Collection, current As VambasFormHooks, i As Long
If QueryUnloadTree(form, mode, pending) Then
 UnloadForm = True
 For i = pending.Count To 1 Step -1
  Set current = pending(i)
  If Not current.FormSite.CompleteUnload(current) Then
   UnloadForm = False
   Exit For
  End If
 Next
End If
EndUnloadTree pending
Exit Function
failed:
Dim number As Long, origin As String, description As String, help As String, context As Long
number = VBA.Err.Number: origin = VBA.Err.Source: description = VBA.Err.Description: help = VBA.Err.HelpFile: context = VBA.Err.HelpContext
EndUnloadTree pending
VBA.Err.Raise number, origin, description, help, context
End Function

' Query the owner before its children. Unload only after all queries succeed.
Public Function QueryUnloadTree(ByVal form As VambasFormHooks, ByVal mode As Integer, ByVal pending As VBA.Collection) As Boolean
If Unloading Or Loading Then Exit Function
pending.Add form
Unloading = True
Dim cancel As Integer
FireLifecycle form, QueryUnloadEvent, cancel, mode
If cancel <> 0 Then Exit Function
Dim instance As VB.Form, child As VambasFormHooks, childWindow As VB.NativeForm
For Each instance In VB.Forms
 Set child = instance
 Set childWindow = child.FormSite.NativeForm
 If Not (childWindow Is Nothing) Then
  If childWindow.VambasOwnedBy(Native) Then
   If Not child.FormSite.QueryUnloadTree(child, OwnerUnloadMode, pending) Then Exit Function
  End If
 End If
Next
QueryUnloadTree = True
End Function

Public Function CompleteUnload(ByVal form As VambasFormHooks) As Boolean
Dim cancel As Integer
FireLifecycle form, UnloadEvent, cancel, 0
If cancel <> 0 Then Exit Function
Reset form
CompleteUnload = True
End Function

' These callbacks enter VB directly, without passing through WithEvents.
Private Sub FireLifecycle(ByVal form As VambasFormHooks, ByVal phase As Integer, ByRef cancel As Integer, ByVal mode As Integer)
Dim scope As VB.VambasEventScope
Set scope = New VB.VambasEventScope
Select Case phase
Case LoadEvent
 form.FireLoad
Case QueryUnloadEvent
 form.FireQueryUnload cancel, mode
Case UnloadEvent
 form.FireUnload cancel
End Select
Set scope = Nothing
End Sub

Public Sub EndUnload()
Unloading = False
End Sub

Private Sub EndUnloadTree(ByVal pending As VBA.Collection)
Dim current As VambasFormHooks
For Each current In pending
 current.FormSite.EndUnload
Next
End Sub

Private Sub Reset(ByVal form As VambasFormHooks)
Loaded = False
VB.Forms.VambasUnregister form
If Not (Native Is Nothing) Then Native.VambasSiteOwner Nothing
form.ClearControls
If Not (Native Is Nothing) Then
 Native.Close
End If
Set Native = Nothing
End Sub

Public Sub ShowForm(ByVal form As VambasFormHooks, ByVal modal As Integer, ByVal OwnerForm As VB.Form)
If modal <> 0 And modal <> 1 Then VBA.Err.Raise 5
Dim hooks As VambasFormHooks
If Not (OwnerForm Is Nothing) Then
 Set hooks = OwnerForm
 If hooks Is form Then VBA.Err.Raise 371
End If
If Not PrepareShow(form) Then Exit Sub
Dim window As VB.NativeForm, owner As VB.NativeForm
Set window = Native
If Not (hooks Is Nothing) Then
 OwnerForm.VambasLoad
 Set owner = hooks.FormSite.NativeForm
 If Not (Native Is window) Then Exit Sub
End If
window.VambasShowForm modal = 1, owner
End Sub

Private Function PrepareShow(ByVal form As VambasFormHooks) As Boolean
LoadForm form
PrepareShow = Loaded
End Function

' Redisplays the native window after a canceled close.
Public Sub ShowNative()
If Loaded Then Native.Show
End Sub

Public Sub HideForm()
If Loaded Then Native.Hide
End Sub

Public Property Get Visible() As Boolean
If Loaded Then Visible = Native.Visible
End Property

Public Sub RunForm(ByVal form As VambasFormHooks)
If PrepareShow(form) Then Native.Run
End Sub

Public Sub PumpEvents()
If Loaded Then Native.PumpEvents
End Sub

' Close even if an application still holds one of the form's controls.
Private Sub Class_Terminate()
If Not (Native Is Nothing) Then Native.Close
End Sub
