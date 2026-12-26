Public Property Get Text() As String
Attribute Text.VB_UserMemId = 0
    Text = VambasGetText(1)
End Property
Public Property Let Text(ByVal value As String)
Attribute Text.VB_UserMemId = 0
    VambasSetText 1, value
End Property
