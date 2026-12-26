Attribute VB_Vambas_Native = "vb_printers"
Option Explicit

Public Property Get Count() As Long
Attribute Count.VB_Vambas_Native = True
End Property

Public Property Get Item(Optional ByVal Index As Variant) As VB.Printer
    If VBA.IsMissing(Index) Then VBA.Err.Raise 450
    Dim result As New VB.Printer
    VambasItem VBA.CLng(Index), result
    Set Item = result
End Property
Attribute Item.VB_UserMemId = 0

Public Property Get Walk() As IUnknown
    Dim results As New VBA.Collection, index As Long
    For index = 0 To Count - 1
        results.Add Item(index)
    Next
    Set Walk = VambasWalk(results)
End Property
Attribute Walk.VB_UserMemId = -4

Private Sub VambasItem(ByVal index As Long, ByVal result As VB.Printer)
Attribute VambasItem.VB_Vambas_Native = True
End Sub

Private Function VambasWalk(ByVal snapshot As VBA.Collection) As IUnknown
Attribute VambasWalk.VB_Vambas_Native = True
End Function
