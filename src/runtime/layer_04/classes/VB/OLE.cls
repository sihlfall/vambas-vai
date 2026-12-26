Attribute VB_Vambas_Native = "vb_ole"
Option Explicit
Implements VB.Control
' The control works as in VB6 while it is empty. Creating a linked or embedded object
' is missing, so that ObjectMove, Resize and Updated are never raised.
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Private VambasBackStyle As Integer
Private VambasSizeMode As Integer
Private VambasAutoActivate As Integer
Private VambasDisplayType As Integer
Private VambasOLETypeAllowed As Integer
Private VambasUpdateOptions As Integer
Private VambasMiscFlags As Integer
Private VambasVerb As Integer
Private VambasFileNumber As Integer
Private VambasAutoVerbMenu As Boolean
Private VambasHostName As String
Private VambasSourceDoc As String
Private VambasSourceItem As String
Private VambasClass As String
Public Event Click()
Public Event DblClick()
Public Event ObjectMove(ByRef Left As Single, ByRef Top As Single, ByRef Width As Single, ByRef Height As Single)
Public Event Resize(ByRef HeightNew As Single, ByRef WidthNew As Single)
Public Event Updated(ByRef Code As Integer)
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared MouseEvents FocusEvents

' VambasShared Element Visible Enabled Bounds TabIndex Window NoStyle Pointer Refresh Help Passive Standard Validation Appearance

Private Sub Class_Initialize()
    VambasBackStyle = 1
    VambasAutoActivate = 2
    VambasOLETypeAllowed = 2
    VambasAutoVerbMenu = True
End Sub

Public Property Get BackColor() As Long
End Property
Public Property Let BackColor(ByVal value As Long)
End Property
Public Property Get BackStyle() As Integer
    VambasCheck
    BackStyle = VambasBackStyle
End Property
Public Property Let BackStyle(ByVal value As Integer)
    VambasSet VambasTransparent, 1 - value
    VambasBackStyle = value
End Property
Public Property Get BorderStyle() As Integer
    BorderStyle = VambasGet(VambasBorder)
End Property
Public Property Let BorderStyle(ByVal value As Integer)
    VambasSet VambasBorder, value
End Property
Public Property Get SizeMode() As Integer
    VambasCheck
    SizeMode = VambasSizeMode
End Property
Public Property Let SizeMode(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 3 Then VBA.Err.Raise 380
    VambasSizeMode = value
End Property
Public Property Get AutoActivate() As Integer
    VambasCheck
    AutoActivate = VambasAutoActivate
End Property
Public Property Let AutoActivate(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 3 Then VBA.Err.Raise 380
    VambasAutoActivate = value
End Property
Public Property Get DisplayType() As Integer
    VambasCheck
    DisplayType = VambasDisplayType
End Property
Public Property Let DisplayType(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 1 Then VBA.Err.Raise 380
    VambasDisplayType = value
End Property
Public Property Get OLETypeAllowed() As Integer
    VambasCheck
    OLETypeAllowed = VambasOLETypeAllowed
End Property
Public Property Let OLETypeAllowed(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 2 Then VBA.Err.Raise 380
    VambasOLETypeAllowed = value
End Property
Public Property Get UpdateOptions() As Integer
    VambasCheck
    UpdateOptions = VambasUpdateOptions
End Property
Public Property Let UpdateOptions(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 2 Then VBA.Err.Raise 380
    VambasUpdateOptions = value
End Property
Public Property Get MiscFlags() As Integer
    VambasCheck
    MiscFlags = VambasMiscFlags
End Property
Public Property Let MiscFlags(ByVal value As Integer)
    VambasCheck
    VambasMiscFlags = value
End Property
Public Property Get Verb() As Integer
    VambasCheck
    Verb = VambasVerb
End Property
Public Property Let Verb(ByVal value As Integer)
    VambasCheck
    VambasVerb = value
End Property
Public Property Get FileNumber() As Integer
    VambasCheck
    FileNumber = VambasFileNumber
End Property
Public Property Let FileNumber(ByVal value As Integer)
    VambasCheck
    VambasFileNumber = value
End Property
Public Property Get AutoVerbMenu() As Boolean
    VambasCheck
    AutoVerbMenu = VambasAutoVerbMenu
End Property
Public Property Let AutoVerbMenu(ByVal value As Boolean)
    VambasCheck
    VambasAutoVerbMenu = value
End Property
Public Property Get HostName() As String
    VambasCheck
    HostName = VambasHostName
End Property
Public Property Let HostName(ByVal value As String)
    VambasCheck
    VambasHostName = value
End Property
Public Property Get SourceDoc() As String
    VambasCheck
    SourceDoc = VambasSourceDoc
End Property
Public Property Let SourceDoc(ByVal value As String)
    VambasCheck
    VambasSourceDoc = value
End Property
Public Property Get SourceItem() As String
    VambasCheck
    SourceItem = VambasSourceItem
End Property
Public Property Let SourceItem(ByVal value As String)
    VambasCheck
    VambasSourceItem = value
End Property
Public Property Get Class() As String
    VambasCheck
    Class = VambasClass
End Property
Public Property Let Class(ByVal value As String)
    VambasCheck
    VambasClass = value
End Property

Public Property Get AppIsRunning() As Boolean
    VambasCheck
End Property
Public Property Get PasteOK() As Boolean
    VambasCheck
End Property
' 3 stands for no object.
Public Property Get OLEType() As Integer
    VambasCheck
    OLEType = 3
End Property

Private Sub VambasNoObject()
    VambasCheck
    VBA.Err.Raise 31004, , "No object"
End Sub
Public Property Get object() As Object
    VambasNoObject
End Property
Public Property Get Picture() As Object
    VambasNoObject
End Property
Public Property Get Data() As Long
    VambasNoObject
End Property
Public Property Get DataText() As String
    VambasNoObject
End Property
Public Property Get LpOleObject() As Long
    VambasNoObject
End Property
Public Property Get ObjectAcceptFormats(ByVal Index As Integer) As String
    VambasNoObject
End Property
Public Property Get ObjectAcceptFormatsCount() As Integer
    VambasNoObject
End Property
Public Property Get ObjectGetFormats(ByVal Index As Integer) As String
    VambasNoObject
End Property
Public Property Get ObjectGetFormatsCount() As Integer
    VambasNoObject
End Property
Public Property Get ObjectVerbs(ByVal Index As Integer) As String
    VambasNoObject
End Property
Public Property Get ObjectVerbsCount() As Integer
    VambasNoObject
End Property
Public Property Get ObjectVerbFlags(ByVal Index As Integer) As Long
    VambasNoObject
End Property

Public Sub Close()
    VambasNoObject
End Sub
Public Sub Update()
    VambasNoObject
End Sub
Public Sub Delete()
    VambasCheck
End Sub
Public Sub FetchVerbs()
    VambasNoObject
End Sub
Public Sub Copy()
    VambasNoObject
End Sub
Public Sub Paste()
    VambasCheck
    VBA.Err.Raise 31007, , "Can't paste"
End Sub
Public Sub DoVerb(Optional ByVal Verb As Variant)
    VambasNoObject
End Sub
Public Sub SaveToFile(ByVal FileNumber As Integer)
    VambasNoObject
End Sub
Public Sub SaveToOle1File(ByVal FileNumber As Integer)
    VambasNoObject
End Sub
' Missing: creating objects. These are the errors of VB6 for a class or file that it
' cannot use.
Public Sub CreateEmbed(ByVal SourceDoc As String, Optional ByVal Class As Variant)
    VambasCheck
    If VBA.Len(SourceDoc) = 0 Then VBA.Err.Raise 31023, , "Invalid or unknown Class"
    VBA.Err.Raise 31039, , "Unable to access source document"
End Sub
Public Sub CreateLink(ByVal SourceDoc As String, Optional ByVal SourceItem As Variant)
    VambasCheck
    VBA.Err.Raise 31031
End Sub
Public Sub ReadFromFile(ByVal FileNumber As Integer)
    VambasCheck
    If FileNumber = 0 Then VBA.Err.Raise 52
    VBA.Err.Raise 75
End Sub
Public Sub InsertObjDlg()
    VambasCheck
    VBA.Err.Raise 445
End Sub
Public Sub PasteSpecialDlg()
    VambasCheck
    VBA.Err.Raise 445
End Sub
' The older form of the methods.
Public Property Get Action() As Integer
    VambasCheck
    VBA.Err.Raise 394
End Property
Public Property Let Action(ByVal value As Integer)
    Select Case value
    Case 0: CreateEmbed VambasSourceDoc, VambasClass
    Case 1: CreateLink VambasSourceDoc, VambasSourceItem
    Case 4: Copy
    Case 5: Paste
    Case 6: Update
    Case 7: DoVerb VambasVerb
    Case 9: Me.Close
    Case 10: Delete
    Case 11: SaveToFile VambasFileNumber
    Case 12: ReadFromFile VambasFileNumber
    Case 14: InsertObjDlg
    Case 15: PasteSpecialDlg
    Case 17: FetchVerbs
    Case 18: SaveToOle1File VambasFileNumber
    Case Else: VBA.Err.Raise 31021, , "Invalid Action"
    End Select
End Property

Friend Sub VambasLoadFrom(ByVal source As VB.OLE, ByVal tabPosition As Integer)
    VambasClone source
    TabIndex = tabPosition
    VambasTag = source.Tag
    VambasWhatsThis = source.WhatsThisHelpID
    BackStyle = source.BackStyle
    VambasSizeMode = source.SizeMode
    VambasAutoActivate = source.AutoActivate
    VambasDisplayType = source.DisplayType
    VambasOLETypeAllowed = source.OLETypeAllowed
    VambasUpdateOptions = source.UpdateOptions
    VambasMiscFlags = source.MiscFlags
    VambasVerb = source.Verb
    VambasFileNumber = source.FileNumber
    VambasAutoVerbMenu = source.AutoVerbMenu
    VambasHostName = source.HostName
    VambasSourceDoc = source.SourceDoc
    VambasSourceItem = source.SourceItem
    VambasClass = source.Class
End Sub
Friend Sub VambasUnload()
    VambasRemove
End Sub
