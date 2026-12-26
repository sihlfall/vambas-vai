Attribute VB_Vambas_Native = "vb_data"
Option Explicit
Implements VB.Control
' The control works as in VB6 while it has no database. Opening one is missing, so
' that Reposition, Validate and Error are never raised.
Private VambasFont As VB.StdFont
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Private VambasBOFAction As Integer
Private VambasEOFAction As Integer
Private VambasRecordsetType As Integer
Private VambasDefaultType As Integer
Private VambasDefaultCursorType As Integer
Private VambasOptions As Integer
Private VambasExclusive As Boolean
Private VambasReadOnly As Boolean
Private VambasConnect As String
Private VambasDatabaseName As String
Private VambasRecordSource As String
Public Event Error(ByRef DataErr As Integer, ByRef Response As Integer)
Public Event Reposition()
Public Event Resize()
Public Event Validate(ByRef Action As Integer, ByRef Save As Integer)
' VambasShared MouseEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds ToolTip NoWindow NoStyle Font Colors Pointer Passive OleDrop OleManual Appearance

Private Sub Class_Initialize()
    VambasRecordsetType = 1
    VambasDefaultType = 2
    VambasConnect = "Access"
End Sub
Private Function VambasGet(ByVal which As Integer) As Long
Attribute VambasGet.VB_Vambas_Native = True
End Function
Private Sub VambasSet(ByVal which As Integer, ByVal value As Long)
Attribute VambasSet.VB_Vambas_Native = True
End Sub

Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal value As String)
End Property
Public Property Get Align() As Integer
End Property
Public Property Let Align(ByVal value As Integer)
End Property
Public Property Get BOFAction() As Integer
    VambasCheck
    BOFAction = VambasBOFAction
End Property
Public Property Let BOFAction(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 1 Then VBA.Err.Raise 380
    VambasBOFAction = value
End Property
Public Property Get EOFAction() As Integer
    VambasCheck
    EOFAction = VambasEOFAction
End Property
Public Property Let EOFAction(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 2 Then VBA.Err.Raise 380
    VambasEOFAction = value
End Property
Public Property Get RecordsetType() As Integer
    VambasCheck
    RecordsetType = VambasRecordsetType
End Property
Public Property Let RecordsetType(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 2 Then VBA.Err.Raise 380
    VambasRecordsetType = value
End Property
Public Property Get DefaultType() As Integer
    VambasCheck
    DefaultType = VambasDefaultType
End Property
Public Property Let DefaultType(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 2 Then VBA.Err.Raise 380
    VambasDefaultType = value
End Property
Public Property Get DefaultCursorType() As Integer
    VambasCheck
    DefaultCursorType = VambasDefaultCursorType
End Property
Public Property Let DefaultCursorType(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 3 Then VBA.Err.Raise 380
    VambasDefaultCursorType = value
End Property
Public Property Get Options() As Integer
    VambasCheck
    Options = VambasOptions
End Property
Public Property Let Options(ByVal value As Integer)
    VambasCheck
    VambasOptions = value
End Property
Public Property Get Exclusive() As Boolean
    VambasCheck
    Exclusive = VambasExclusive
End Property
Public Property Let Exclusive(ByVal value As Boolean)
    VambasCheck
    VambasExclusive = value
End Property
Public Property Get ReadOnly() As Boolean
    VambasCheck
    ReadOnly = VambasReadOnly
End Property
Public Property Let ReadOnly(ByVal value As Boolean)
    VambasCheck
    VambasReadOnly = value
End Property
Public Property Get Connect() As String
    VambasCheck
    Connect = VambasConnect
End Property
Public Property Let Connect(ByVal value As String)
    VambasCheck
    VambasConnect = value
End Property
Public Property Get DatabaseName() As String
    VambasCheck
    DatabaseName = VambasDatabaseName
End Property
Public Property Let DatabaseName(ByVal value As String)
    VambasCheck
    VambasDatabaseName = value
End Property
Public Property Get RecordSource() As String
    VambasCheck
    RecordSource = VambasRecordSource
End Property
Public Property Let RecordSource(ByVal value As String)
    VambasCheck
    VambasRecordSource = value
End Property

Public Property Get Database() As Object
    VambasCheck
End Property
Public Property Get Recordset() As Object
    VambasCheck
End Property
Public Property Set Recordset(ByVal value As Object)
    VambasCheck
    If Not (value Is Nothing) Then VBA.Err.Raise 13
End Property
' Missing: opening a database.
Public Sub Refresh()
    VambasCheck
    If VBA.Len(VambasDatabaseName) = 0 Then Exit Sub
    If VambasFileExists(VambasDatabaseName) Then VBA.Err.Raise 445
    VBA.Err.Raise 3024
End Sub
Private Function VambasFileExists(ByVal path As String) As Boolean
    On Error GoTo missing
    VambasFileExists = (VBA.GetAttr(path) And 16) = 0
missing:
End Function
Public Sub UpdateControls()
    VambasCheck
    VBA.Err.Raise 91
End Sub
Public Sub UpdateRecord()
    VambasCheck
    VBA.Err.Raise 91
End Sub
Public Sub ZOrder(Optional ByVal Position As Integer = 0)
End Sub

' A Data control has no TabIndex.
Friend Sub VambasLoadFrom(ByVal source As VB.Data, ByVal tabPosition As Integer)
    VambasClone source
    OLEDropMode = source.OLEDropMode
    VambasTag = source.Tag
    VambasWhatsThis = source.WhatsThisHelpID
    VambasBOFAction = source.BOFAction
    VambasEOFAction = source.EOFAction
    VambasRecordsetType = source.RecordsetType
    VambasDefaultType = source.DefaultType
    VambasDefaultCursorType = source.DefaultCursorType
    VambasOptions = source.Options
    VambasExclusive = source.Exclusive
    VambasReadOnly = source.ReadOnly
    VambasConnect = source.Connect
    VambasDatabaseName = source.DatabaseName
    VambasRecordSource = source.RecordSource
    If Not (source.VambasOwnFont Is Nothing) Then VambasCopyFont Font, source.VambasOwnFont
End Sub
Friend Sub VambasUnload()
    VambasRemove
    Set VambasFont = Nothing
End Sub
