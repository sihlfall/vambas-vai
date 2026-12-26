Option Explicit
' The names of an incoming drag are a copy that the program can change. The error
' numbers are those of VB6: llvm/audits/data-object/2026-12-25-vb6-wine.
Private Paths As New VBA.Collection

Friend Sub VambasAttach(ByVal value As VBA.Collection)
    Set Paths = value
End Sub

Private Function Position(ByVal Index As Variant, ByVal last As Long) As Long
    If Not VBA.IsNumeric(Index) Then VBA.Err.Raise &H80020005
    Position = VBA.CLng(Index)
    If Position < 1 Or Position > last Then VBA.Err.Raise &H8002000B
End Function

Public Sub Add(ByVal Filename As String, Optional ByVal Index As Variant)
    Dim place As Long
    place = Paths.Count + 1
    If Not VBA.IsMissing(Index) Then place = Position(Index, place)
    If place > Paths.Count Then
        Paths.Add Filename
    Else
        Paths.Add Filename, , place
    End If
End Sub

Public Sub Remove(ByVal Index As Variant)
    Paths.Remove Position(Index, Paths.Count)
End Sub

Public Sub Clear()
    Do While Paths.Count > 0
        Paths.Remove 1
    Loop
End Sub

Public Property Get Count() As Long
    Count = Paths.Count
End Property

Public Property Get Item(ByVal Index As Long) As String
Attribute Item.VB_UserMemId = 0
    Item = Paths.Item(Position(Index, Paths.Count))
End Property

Public Property Get [_NewEnum]() As Object
Attribute [_NewEnum].VB_UserMemId = -4
    Set [_NewEnum] = Paths.[_NewEnum]
End Property
