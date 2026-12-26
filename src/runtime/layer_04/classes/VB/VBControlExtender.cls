Attribute VB_Vambas_Native = "vb_vbcontrolextender"
Option Explicit
Implements VB.Control
Private WithEvents Surface As VB.PictureBox
Private TagValue As String
Private HasDefaultBinding As Boolean
Private CanFocus As Boolean
Private DataChangedValue As Boolean
Private HelpContext As Long
Public Event Resize()
Public Event GotFocus()
Public Event LostFocus()
Public Event VambasShow()
Public Event VambasHide()

Friend Sub VambasAttach(ByVal value As VB.PictureBox, ByVal defaultBinding As Boolean, ByVal canGetFocus As Boolean)
    Set Surface = value
    HasDefaultBinding = defaultBinding
    CanFocus = canGetFocus
    DataChangedValue = False
End Sub

' The control's surface. A reference to a missing array element raises 340 here.
Private Property Get Site() As VB.PictureBox
    VambasCheck
    Set Site = Surface
End Property
Private Sub VambasCheck()
Attribute VambasCheck.VB_Vambas_Native = True
End Sub
Friend Sub VambasUseMissing(ByVal sibling As VB.VBControlExtender, ByVal arrayIndex As Integer)
Attribute VambasUseMissing.VB_Vambas_Native = True
End Sub
' The index of an array element, loaded or missing, otherwise -1.
Friend Property Get VambasIndex() As Integer
Attribute VambasIndex.VB_Vambas_Native = True
End Property
Private Sub VambasUnsite()
Attribute VambasUnsite.VB_Vambas_Native = True
End Sub
Friend Property Get VambasSurface() As VB.PictureBox
    Set VambasSurface = Surface
End Property
' Ends the connection to the control. An array element becomes missing.
Friend Sub VambasRelease()
    VambasUnsite
    Set Surface = Nothing
    TagValue = ""
    HelpContext = 0
End Sub
' A hidden surface with the container, bounds and enabled state of this one.
Friend Function VambasNewSurface() As VB.PictureBox
    Dim created As New VB.PictureBox
    created.VambasAttachBeside Surface
    Set VambasNewSurface = created
End Function
' Copies the other properties that Load takes from an existing element.
Friend Sub VambasLoadFrom(ByVal source As VB.VBControlExtender, ByVal tabPosition As Integer)
    Dim original As VB.PictureBox
    Set original = source.VambasSurface
    Surface.TabIndex = tabPosition
    Surface.TabStop = original.TabStop
    Surface.VambasToolTipText = original.VambasToolTipText
    Surface.VambasHelpContextID = original.VambasHelpContextID
    Surface.VambasDragMode = original.VambasDragMode
    If Not (original.VambasDragIcon Is Nothing) Then Set Surface.VambasDragIcon = original.VambasDragIcon
    TagValue = source.Tag
    HelpContext = source.HelpContextID
End Sub

Public Property Get Container() As Object
    If Site Is Nothing Then VBA.Err.Raise 398
    Set Container = Site.Container
End Property

Public Property Get Parent() As Object
    If Site Is Nothing Then VBA.Err.Raise 398
    Set Parent = Site.VambasParent
End Property

Public Property Get DataChanged() As Boolean
    VambasCheck
    If Not HasDefaultBinding Then VBA.Err.Raise 438
    DataChanged = DataChangedValue
End Property
Public Property Let DataChanged(ByVal Value As Boolean)
    VambasCheck
    If Not HasDefaultBinding Then VBA.Err.Raise 438
    DataChangedValue = Value
End Property
Public Property Set Container(ByVal value As Object)
    If Site Is Nothing Then VBA.Err.Raise 398
    Set Site.Container = value
End Property
Public Property Get Object() As Object
    If Site Is Nothing Then VBA.Err.Raise 398
    Set Object = Site.VambasObject
End Property
Public Property Get Name() As String
    Name = Site.Name
End Property
Public Property Get Index() As Integer
    Index = Site.Index
End Property
Friend Property Let ScaleMode(ByVal value As Integer)
    Site.ScaleMode = value
End Property
Friend Sub VambasLoadBound(ByVal field As Integer, ByVal value As Single)
    Site.VambasSetBound field, value, True
End Sub

Public Property Get Left() As Single
    Left = Site.VambasGetBound(0)
End Property
Public Property Let Left(ByVal value As Single)
    Site.VambasSetBound 0, value
End Property

Public Property Get Top() As Single
    Top = Site.VambasGetBound(1)
End Property
Public Property Let Top(ByVal value As Single)
    Site.VambasSetBound 1, value
End Property

Public Property Get Width() As Single
    Width = Site.VambasGetBound(2)
End Property
Public Property Let Width(ByVal value As Single)
    Site.VambasSetBound 2, value
End Property

Public Property Get Height() As Single
    Height = Site.VambasGetBound(3)
End Property
Public Property Let Height(ByVal value As Single)
    Site.VambasSetBound 3, value
End Property

Private Sub Surface_VambasShow()
    RaiseEvent VambasShow
End Sub
Private Sub Surface_VambasResize()
    RaiseEvent Resize
End Sub

Public Property Get Align() As Integer
    Align = Site.VambasAlign
End Property
Public Property Let Align(ByVal value As Integer)
    Site.VambasAlign = value
End Property
Public Sub Move(ByVal Left As Single, Optional ByVal Top As Variant, Optional ByVal Width As Variant, Optional ByVal Height As Variant)
    Dim y As Single, cx As Single, cy As Single, count As Integer
    count = 1
    If Not VBA.IsMissing(Top) Then count = 2
    If Not VBA.IsMissing(Width) Then
        If count <> 2 Then VBA.Err.Raise 448
        count = 3
    End If
    If Not VBA.IsMissing(Height) Then
        If count <> 3 Then VBA.Err.Raise 448
        count = 4
    End If
    If count >= 2 Then y = VBA.CSng(Top)
    If count >= 3 Then cx = VBA.CSng(Width)
    If count >= 4 Then cy = VBA.CSng(Height)
    Site.VambasMove Left, y, cx, cy, count
End Sub

Public Property Get Enabled() As Boolean
    Enabled = Site.Enabled
End Property
Public Property Let Enabled(ByVal value As Boolean)
    Site.Enabled = value
End Property

Public Property Get Visible() As Boolean
    Visible = Site.Visible
End Property
Public Property Let Visible(ByVal value As Boolean)
    Site.VambasSetVisible value
    If Not value Then RaiseEvent VambasHide
End Property

Public Property Get TabIndex() As Integer
    VambasCheck
    If Not CanFocus Then VBA.Err.Raise 438
    TabIndex = Site.TabIndex
End Property
Public Property Let TabIndex(ByVal value As Integer)
    VambasCheck
    If Not CanFocus Then VBA.Err.Raise 438
    VambasTabIndex = value
End Property
Friend Property Let VambasTabIndex(ByVal value As Integer)
    Site.TabIndex = value
End Property

Public Property Get TabStop() As Boolean
    VambasCheck
    If Not CanFocus Then VBA.Err.Raise 438
    TabStop = Site.TabStop
End Property
Public Property Let TabStop(ByVal value As Boolean)
    VambasCheck
    If Not CanFocus Then VBA.Err.Raise 438
    VambasTabStop = value
End Property
Friend Property Let VambasTabStop(ByVal value As Boolean)
    Site.TabStop = value
End Property

Public Sub SetFocus()
    VambasCheck
    If Not CanFocus Then VBA.Err.Raise 438
    Site.VambasSetFocus
End Sub

Public Property Get Default() As Boolean
    Default = Site.VambasDefault
End Property
Public Property Let Default(ByVal value As Boolean)
    Site.VambasDefault = value
End Property
Public Property Get Cancel() As Boolean
    Cancel = Site.VambasCancel
End Property
Public Property Let Cancel(ByVal value As Boolean)
    Site.VambasCancel = value
End Property

Public Property Get Tag() As String
    VambasCheck
    Tag = TagValue
End Property
Public Property Let Tag(ByVal value As String)
    VambasCheck
    TagValue = value
End Property

Public Property Get ToolTipText() As String
    ToolTipText = Site.VambasToolTipText
End Property
Public Property Let ToolTipText(ByVal value As String)
    Site.VambasToolTipText = value
End Property

Public Property Get WhatsThisHelpID() As Long
    WhatsThisHelpID = Site.VambasHelpContextID
End Property
Public Property Let WhatsThisHelpID(ByVal value As Long)
    Site.VambasHelpContextID = value
End Property
Public Property Get HelpContextID() As Long
    VambasCheck
    HelpContextID = HelpContext
End Property
Public Property Let HelpContextID(ByVal value As Long)
    VambasCheck
    HelpContext = value
End Property

Public Sub ZOrder(Optional ByVal Position As Variant = 0)
    If VBA.IsNull(Position) Or VBA.IsError(Position) Then VBA.Err.Raise 13
    If VBA.IsObject(Position) Then
        If Position Is Nothing Then VBA.Err.Raise 13
    End If
    Site.VambasZOrder VBA.CInt(Position)
End Sub

Public Property Get DragMode() As Integer
    DragMode = Site.VambasDragMode
End Property
Public Property Let DragMode(ByVal Value As Integer)
    Site.VambasDragMode = Value
End Property
Public Property Get DragIcon() As Object
    Set DragIcon = Site.VambasDragIcon
End Property
Public Property Set DragIcon(ByVal Value As Object)
    Set Site.VambasDragIcon = Value
End Property
Public Property Let DragIcon(ByVal Value As Object)
    Set Site.VambasDragIcon = Value
End Property
Public Sub Drag(Optional ByVal Action As Variant = 1)
    If VBA.IsNull(Action) Or VBA.IsError(Action) Then VBA.Err.Raise 13
    Site.VambasDrag VBA.CInt(Action)
End Sub

Private Property Get Control_Name() As String
    Control_Name = Name
End Property
Private Property Get Control_Index() As Integer
    Control_Index = Index
End Property
Private Property Get Control_Enabled() As Boolean
    Control_Enabled = Enabled
End Property
Private Property Let Control_Enabled(ByVal value As Boolean)
    Enabled = value
End Property
Private Property Get Control_hWnd() As LongPtr
    Dim instance As Object
    Set instance = Me.Object
    Control_hWnd = instance.hWnd
End Property
Private Property Get Control_Style() As Integer
    VBA.Err.Raise 438
End Property

Private Property Get Control_Container() As Object
    Set Control_Container = Container
End Property
Private Property Set Control_Container(ByVal value As Object)
    Set Container = value
End Property
