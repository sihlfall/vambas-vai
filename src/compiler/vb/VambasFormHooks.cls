' Callbacks from VambasFormSite into a compiled form. Each native form
' implements this interface with generated forwarders to its designer
' controls and Form_* handlers. Not an application API.
Option Explicit

' Applies the persisted Form properties to native and creates the controls.
Public Sub CreateControls(ByVal native As VB.NativeForm)
End Sub

' Releases the form-owned control wrappers.
Public Sub ClearControls()
End Sub

' Loads or unloads the control array element that element refers to. False if
' it belongs to no array of this form.
Public Function ChangeElement(ByVal element As Object, ByVal loading As Boolean) As Boolean
End Function

' The form site used to resolve Show ownership and unload owned forms.
Public Property Get FormSite() As VB.VambasFormSite
End Property

Public Sub FireLoad()
End Sub

Public Sub FireQueryUnload(cancel As Integer, ByVal mode As Integer)
End Sub

Public Sub FireUnload(cancel As Integer)
End Sub
