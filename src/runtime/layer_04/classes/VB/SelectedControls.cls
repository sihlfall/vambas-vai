Option Explicit
Private Page As VB.PropertyPage

Friend Sub VambasAttach(ByVal Value As VB.PropertyPage)
    Set Page = Value
End Sub

Public Property Get Count() As Long
    Count = Page.VambasCount()
End Property

Public Property Get Item(ByVal Index As Long) As Object
Attribute Item.VB_UserMemId = 0
    Set Item = Page.VambasItem(Index)
End Property
