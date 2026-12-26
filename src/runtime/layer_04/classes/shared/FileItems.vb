Public Property Get List(ByVal Index As Integer) As String
End Property
Public Property Get ListCount() As Integer
    ListCount = VambasGet(VambasListCount)
End Property
Public Property Get ListIndex() As Integer
    ListIndex = VambasGet(VambasListIndex)
End Property
Public Property Let ListIndex(ByVal value As Integer)
    VambasSet VambasListIndex, value
End Property
Public Property Get TopIndex() As Integer
    TopIndex = VambasGet(VambasTopIndex)
End Property
Public Property Let TopIndex(ByVal value As Integer)
    VambasSet VambasTopIndex, value
End Property
