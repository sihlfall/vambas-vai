Public Sub AddItem(ByVal Item As String, Optional ByVal Index As Variant)
    If VBA.IsMissing(Index) Then
        VambasInsert Item, 0, False
    Else
        VambasInsert Item, VBA.CInt(Index), True
    End If
End Sub
Public Sub RemoveItem(ByVal Index As Integer)
    VambasDelete Index
End Sub
Public Sub Clear()
End Sub
Private Sub VambasInsert(ByVal Item As String, ByVal position As Long, ByVal explicit As Boolean)
Attribute VambasInsert.VB_Vambas_Native = True
End Sub
Friend Property Let VambasLoadItems(ByVal value As String)
    VambasFill value
End Property
Private Sub VambasFill(ByVal list As String)
Attribute VambasFill.VB_Vambas_Native = True
End Sub
Private Sub VambasDelete(ByVal position As Long)
Attribute VambasDelete.VB_Vambas_Native = True
End Sub
Public Property Get List(ByVal Index As Integer) As String
End Property
Public Property Let List(ByVal Index As Integer, ByVal value As String)
End Property
Public Property Get ItemData(ByVal Index As Integer) As Long
End Property
Public Property Let ItemData(ByVal Index As Integer, ByVal value As Long)
End Property
Public Property Get ListCount() As Integer
    ListCount = VambasGet(VambasListCount)
End Property
Public Property Get NewIndex() As Integer
    NewIndex = VambasGet(VambasNewIndex)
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
Public Property Get Sorted() As Boolean
    Sorted = VambasGet(VambasSorted) <> 0
End Property
Public Property Let Sorted(ByVal value As Boolean)
    VambasReadOnly "Sorted"
End Property
Friend Property Let VambasLoadSorted(ByVal value As Boolean)
    VambasDesign VambasSorted, value
End Property
Public Property Get IntegralHeight() As Boolean
    IntegralHeight = VambasGet(VambasIntegral) <> 0
End Property
Public Property Let IntegralHeight(ByVal value As Boolean)
    VambasReadOnly "IntegralHeight"
End Property
Friend Property Let VambasLoadIntegralHeight(ByVal value As Boolean)
    VambasDesign VambasIntegral, value
End Property
