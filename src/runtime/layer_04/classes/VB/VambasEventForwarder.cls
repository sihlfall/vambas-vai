Attribute VB_Vambas_Native = "vb_vambaseventforwarder"
Option Explicit
' Delivers the events of a control that Load created to the handlers of the
' WithEvents field that holds a designer element of the same array.
Friend Sub Connect(ByVal owner As Object, ByVal prototype As Object, ByVal source As Object, ByVal arrayIndex As Integer)
Attribute Connect.VB_Vambas_Native = True
End Sub
