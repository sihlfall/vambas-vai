Attribute VB_Vambas_Native = "vb_dataobject"
Attribute VB_Creatable = False
Option Explicit
Private VambasFiles As VB.DataObjectFiles
Private VambasSource As VB.DataObject ' For the object of OLESetData, that of OLEStartDrag.
Public Event VambasRequest(ByRef Format As Integer)

Public Sub Clear()
    VambasClear
    Files.Clear
End Sub
Private Sub VambasClear()
Attribute VambasClear.VB_Vambas_Native = True
End Sub
' The object that OLESetData gets. It shows the data of this one until the handler returns.
Friend Function VambasForRequest() As VB.DataObject
    Dim Data As VB.DataObject
    Set Data = New VB.DataObject
    Data.VambasUse Me
    Set VambasForRequest = Data
End Function
Friend Sub VambasUse(ByVal source As VB.DataObject)
    Set VambasSource = source
    VambasShare source
End Sub
Private Sub VambasShare(ByVal source As VB.DataObject)
Attribute VambasShare.VB_Vambas_Native = True
End Sub
Public Function GetFormat(ByVal Format As Integer) As Boolean
Attribute GetFormat.VB_Vambas_Native = True
End Function
Public Function GetData(ByVal Format As Integer) As Variant
    If Format = 2 Or Format = 3 Or Format = 8 Or Format = 9 Or Format = 14 Then
        Dim picture As New VB.StdPicture
        VambasReadPicture picture, Format
        Set GetData = picture
    Else
        GetData = VambasReadData(Format)
    End If
End Function
Private Function VambasReadData(ByVal Format As Integer) As Variant
Attribute VambasReadData.VB_Vambas_Native = True
End Function
Private Sub VambasReadPicture(ByVal picture As VB.StdPicture, ByVal Format As Integer)
Attribute VambasReadPicture.VB_Vambas_Native = True
End Sub
Private Sub VambasRequireData()
Attribute VambasRequireData.VB_Vambas_Native = True
End Sub
Public Property Get Files() As VB.DataObjectFiles
    VambasRequireData
    If Not (VambasSource Is Nothing) Then
        Set Files = VambasSource.Files
        Exit Property
    End If
    If VambasFiles Is Nothing Then
        Dim paths As New VBA.Collection, filesList As New VB.DataObjectFiles
        VambasReadFiles paths
        filesList.VambasAttach paths
        Set VambasFiles = filesList
    End If
    Set Files = VambasFiles
End Property
' For data of the program's own, keeps the collection, which it can fill.
Private Sub VambasReadFiles(ByVal paths As VBA.Collection)
Attribute VambasReadFiles.VB_Vambas_Native = True
End Sub
Public Sub SetData(Optional ByVal Data As Variant, Optional ByVal Format As Variant)
    Dim kind As Integer
    kind = 1
    If Not VBA.IsMissing(Format) Then kind = VBA.CInt(Format)
    If VBA.IsObject(Data) Then
        If VBA.IsMissing(Format) Then kind = 0 ' The one of the picture.
    ElseIf kind = 0 Then
        kind = 1
    End If
    If kind = 1 And Not (VBA.IsMissing(Data) Or VBA.IsObject(Data)) Then
        VambasSetData VBA.CStr(Data), kind, False
    Else
        VambasSetData Data, kind, VBA.IsMissing(Data)
    End If
End Sub
Private Sub VambasSetData(ByVal Data As Variant, ByVal Format As Integer, ByVal Deferred As Boolean)
Attribute VambasSetData.VB_Vambas_Native = True
End Sub
Friend Sub VambasEnd()
Attribute VambasEnd.VB_Vambas_Native = True
End Sub
Friend Sub VambasAdopt(ByVal handle As LongPtr)
Attribute VambasAdopt.VB_Vambas_Native = True
End Sub
