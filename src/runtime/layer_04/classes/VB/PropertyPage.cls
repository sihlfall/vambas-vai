Attribute VB_Vambas_Native = "vb_propertypage"
Option Explicit
Public AutoRedraw As Boolean
Private PageControls As New VB.PropertyPageControls

Public Property Get Controls() As VB.PropertyPageControls
    Set Controls = PageControls
End Property

Public Property Get hWnd() As LongPtr
End Property

Public Property Get ScaleMode() As Integer
End Property
Public Property Let ScaleMode(ByVal Value As Integer)
End Property
Public Property Get ScaleWidth() As Single
End Property
Public Property Get ScaleHeight() As Single
End Property

Public Property Get Changed() As Boolean
End Property
Public Property Let Changed(ByVal Value As Boolean)
End Property

Public Sub ValidateControls()
End Sub
Public Sub Refresh()
End Sub

Public Property Get SelectedControls() As VB.SelectedControls
    Dim selection As New VB.SelectedControls
    selection.VambasAttach Me
    Set SelectedControls = selection
End Property

Friend Sub VambasAttach(ByVal Context As LongPtr)
Attribute VambasAttach.VB_Vambas_Native = True
End Sub
Friend Function VambasCount() As Long
Attribute VambasCount.VB_Vambas_Native = True
End Function
Friend Function VambasItem(ByVal Index As Long) As Object
Attribute VambasItem.VB_Vambas_Native = True
End Function
