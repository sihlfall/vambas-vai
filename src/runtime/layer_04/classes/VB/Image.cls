Attribute VB_Vambas_Native = "vb_image"
Option Explicit
Implements VB.Control
Private VambasEmptyPicture As Object
Private VambasTag As String

Public Event Click()
Public Event DblClick()
' VambasShared MouseEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds Refresh ToolTip NoWindow NoStyle OleDrop OlePicture OleDrag

Public Property Get Stretch() As Boolean
End Property
Public Property Let Stretch(ByVal value As Boolean)
End Property
Public Property Get Appearance() As Integer
End Property
Public Property Let Appearance(ByVal value As Integer)
End Property
Public Property Get BorderStyle() As Integer
End Property
Public Property Let BorderStyle(ByVal value As Integer)
End Property

Public Property Get Picture() As Object
    Set Picture = VambasPicture()
    If Picture Is Nothing Then
        If VambasEmptyPicture Is Nothing Then
            Set VambasEmptyPicture = VambasEmptySitePicture()
            If VambasEmptyPicture Is Nothing Then Set VambasEmptyPicture = New VB.StdPicture
        End If
        Set Picture = VambasEmptyPicture
    End If
End Property

Private Function VambasPicture() As Object
Attribute VambasPicture.VB_Vambas_Native = True
End Function
Private Function VambasEmptySitePicture() As Object
Attribute VambasEmptySitePicture.VB_Vambas_Native = True
End Function
Public Property Set Picture(ByVal value As Object)
End Property

Public Property Let Picture(ByVal value As Object)
    Set Picture = value
End Property

Public Property Let PictureData(ByVal value As String)
    Dim candidate As New VB.StdPicture
    candidate.VambasLoadData value
    Set Picture = candidate
End Property

' An Image has no TabIndex.
Friend Sub VambasLoadFrom(ByVal source As VB.Image, ByVal tabPosition As Integer)
    VambasClone source
    OLEDropMode = source.OLEDropMode
    OLEDragMode = source.OLEDragMode
    VambasTag = source.Tag
End Sub
Friend Sub VambasUnload()
    VambasRemove
End Sub
