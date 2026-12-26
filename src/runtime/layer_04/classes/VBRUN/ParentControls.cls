Attribute VB_Vambas_Native = "vbrun_parentcontrols"
Option Explicit

Public Property Get Count() As Long
End Property
Public Property Get Item(ByVal index As Long) As Object
Attribute Item.VB_UserMemId = 0
End Property
Public Property Get ParentControlsType() As Long
End Property
Public Property Let ParentControlsType(ByVal value As Long)
End Property
Public Property Get Walk() As IUnknown
Attribute Walk.VB_UserMemId = -4
End Property
Friend Sub VambasAttach(ByVal surface As VB.PictureBox)
Attribute VambasAttach.VB_Vambas_Native = True
End Sub
Friend Sub VambasCheck()
Attribute VambasCheck.VB_Vambas_Native = True
End Sub
