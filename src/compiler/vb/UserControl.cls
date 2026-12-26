Attribute VB_Vambas_Native = "vb_usercontrol"
Option Explicit
Private WithEvents Surface As VB.PictureBox
Private HostExtender As New VB.VBControlExtender
Private HostAmbient As New VB.AmbientProperties
Private HostParents As New VBRUN.ParentControls
Private HostChildren As VBRUN.ContainedControls
Private RightToLeftValue As Boolean
Private EmptyPicture As Object
Private PendingPicture As Object
Private EmptyMouseIcon As Object
Private WithEvents Outgoing As VB.DataObject
Private OptionValue As Boolean
Private Children As VB.ControlsCollection
Private Initializing As Boolean
Private PreviewKeys As Boolean
Private HitBehaviorValue As Integer
Private PaletteModeValue As Integer
Private CustomPalette As Object
Private Mask As Object
Private MaskColorValue As Long
Private ClipBehaviorValue As Integer
Private WithEvents AsyncReader As VB.VambasAsyncReader

Public Event AsyncReadProgress(ByRef AsyncProp As VB.AsyncProperty)
Public Event AsyncReadComplete(ByRef AsyncProp As VB.AsyncProperty)
Public Event VambasPropertyChanged(ByVal PropertyName As String)

Public Event OLEStartDrag(ByRef Data As VB.DataObject, ByRef AllowedEffects As Long)
Public Event OLESetData(ByRef Data As VB.DataObject, ByRef DataFormat As Integer)
Public Event OLEGiveFeedback(ByRef Effect As Long, ByRef DefaultCursors As Boolean)
Public Event OLECompleteDrag(ByRef Effect As Long)
Public Event OLEDragOver(ByRef Data As VB.DataObject, ByRef Effect As Long, ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single, ByRef State As Integer)
Public Event OLEDragDrop(ByRef Data As VB.DataObject, ByRef Effect As Long, ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single)
Public Event DragOver(ByRef Source As VB.Control, ByRef X As Single, ByRef Y As Single, ByRef State As Integer)
Public Event DragDrop(ByRef Source As VB.Control, ByRef X As Single, ByRef Y As Single)
Public Event Paint()
Public Event AccessKeyPress(ByRef KeyAscii As Integer)
Public Event AmbientChanged(ByRef PropertyName As String)
Public Event Click()
Public Event DblClick()
Public Event MouseDown(ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single)
Public Event MouseMove(ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single)
Public Event MouseUp(ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single)
Public Event KeyDown(ByRef KeyCode As Integer, ByRef Shift As Integer)
Public Event KeyUp(ByRef KeyCode As Integer, ByRef Shift As Integer)
Public Event KeyPress(ByRef KeyAscii As Integer)
Public Event HitTest(ByRef X As Single, ByRef Y As Single, ByRef HitResult As Integer)
Public Event VambasControlInfo(ByRef handled As Boolean, ByRef count As Integer, ByRef table As LongPtr, ByRef flags As Long)
Public Event VambasMnemonic(ByRef handled As Boolean, ByVal window As LongPtr, ByVal message As Long, ByVal key As LongPtr, ByVal data As LongPtr, ByVal shift As Long)

Public Sub AsyncRead(ByVal Target As String, ByVal AsyncType As AsyncTypeConstants, Optional ByVal PropertyName As String = "", Optional ByVal AsyncReadOptions As AsyncReadConstants = 0)
    If AsyncReader Is Nothing Then Set AsyncReader = New VB.VambasAsyncReader
    Dim result As New VB.AsyncProperty
    AsyncReader.Start result, Target, AsyncType, PropertyName, AsyncReadOptions
End Sub

Public Sub CancelAsyncRead(Optional ByVal PropertyName As String = "")
    If AsyncReader Is Nothing Then Set AsyncReader = New VB.VambasAsyncReader
    AsyncReader.Cancel PropertyName
End Sub

Private Sub AsyncReader_Progress(ByRef AsyncProp As VB.AsyncProperty)
    RaiseEvent AsyncReadProgress(AsyncProp)
End Sub

Private Sub AsyncReader_Complete(ByRef AsyncProp As VB.AsyncProperty)
    RaiseEvent AsyncReadComplete(AsyncProp)
End Sub

Private Sub Surface_VambasClick()
    RaiseEvent Click
End Sub

Private Sub Surface_VambasDblClick()
    RaiseEvent DblClick
End Sub

Private Sub Surface_VambasMouseDown(Button As Integer, Shift As Integer, X As Single, Y As Single)
    RaiseEvent MouseDown(Button, Shift, X, Y)
End Sub

Private Sub Surface_VambasMouseMove(Button As Integer, Shift As Integer, X As Single, Y As Single)
    RaiseEvent MouseMove(Button, Shift, X, Y)
End Sub

Private Sub Surface_VambasMouseUp(Button As Integer, Shift As Integer, X As Single, Y As Single)
    RaiseEvent MouseUp(Button, Shift, X, Y)
End Sub

Private Sub Surface_VambasKeyDown(ByRef KeyCode As Integer, ByRef Shift As Integer)
    RaiseEvent KeyDown(KeyCode, Shift)
End Sub

Private Sub Surface_VambasKeyUp(ByRef KeyCode As Integer, ByRef Shift As Integer)
    RaiseEvent KeyUp(KeyCode, Shift)
End Sub

Private Sub Surface_VambasKeyPress(ByRef KeyAscii As Integer)
    RaiseEvent KeyPress(KeyAscii)
End Sub

Private Sub Surface_VambasHitTest(X As Single, Y As Single, HitResult As Integer)
    RaiseEvent HitTest(X, Y, HitResult)
End Sub

Private Sub Surface_VambasControlInfo(ByRef handled As Boolean, ByRef count As Integer, ByRef table As LongPtr, ByRef flags As Long)
    RaiseEvent VambasControlInfo(handled, count, table, flags)
End Sub

Private Sub Surface_VambasMnemonic(ByRef handled As Boolean, ByVal window As LongPtr, ByVal message As Long, ByVal key As LongPtr, ByVal data As LongPtr, ByVal shift As Long)
    RaiseEvent VambasMnemonic(handled, window, message, key, data, shift)
End Sub

Private Sub Class_Initialize()
    HitBehaviorValue = 1
    PaletteModeValue = 3
    MaskColorValue = vbButtonFace
    ClipBehaviorValue = 1
End Sub

Public Property Get KeyPreview() As Boolean
    KeyPreview = PreviewKeys
End Property

Public Property Let KeyPreview(ByVal value As Boolean)
    If Not (Surface Is Nothing) Then Surface.VambasKeyPreview = value
    PreviewKeys = value
End Property

Public Property Get HitBehavior() As Integer
    HitBehavior = HitBehaviorValue
End Property

Public Property Let HitBehavior(ByVal value As Integer)
    If value < 0 Or value > 2 Then VBA.Err.Raise 380
    If Not (Surface Is Nothing) Then Surface.VambasHitBehavior = value
    HitBehaviorValue = value
End Property

Public Property Get PaletteMode() As Integer
    PaletteMode = PaletteModeValue
End Property

Public Property Let PaletteMode(ByVal value As Integer)
    If value < 0 Or value > 4 Then VBA.Err.Raise 380
    If Not (Surface Is Nothing) Then Surface.VambasPaletteMode = value
    PaletteModeValue = value
End Property

Public Property Get Palette() As Object
    Set Palette = CustomPalette
End Property

Public Property Set Palette(ByVal value As Object)
    If Not (Surface Is Nothing) Then Set Surface.VambasPalette = value
    Set CustomPalette = value
End Property

Public Property Let VambasPaletteData(ByVal value As String)
    Dim picture As New VB.StdPicture
    picture.VambasLoadData value
    Set Palette = picture
End Property

Public Property Get MaskColor() As Long
    MaskColor = MaskColorValue
End Property

Public Property Let MaskColor(ByVal value As Long)
    If Not (Surface Is Nothing) Then Surface.VambasMaskColor = value
    MaskColorValue = value
End Property

Public Property Get MaskPicture() As Object
    Set MaskPicture = Mask
End Property

Public Property Set MaskPicture(ByVal value As Object)
    If Not (Surface Is Nothing) Then Set Surface.VambasMaskPicture = value
    Set Mask = value
End Property

Public Property Let VambasMaskPictureData(ByVal value As String)
    Dim picture As New VB.StdPicture
    picture.VambasLoadData value
    Set MaskPicture = picture
End Property

Public Property Get ClipBehavior() As Integer
    ClipBehavior = ClipBehaviorValue
End Property

Public Property Let ClipBehavior(ByVal value As Integer)
    If value <> 0 And value <> 1 Then VBA.Err.Raise 380
    If Not (Surface Is Nothing) Then Surface.VambasClipBehavior = value
    ClipBehaviorValue = value
End Property

Friend Sub VambasAttach(ByVal value As VB.PictureBox, ByVal displayName As String, ByVal Index As Integer, ByVal instance As Object, ByVal alignable As Boolean, ByVal defaultBinding As Boolean, ByVal canFocus As Boolean, ByVal hasDC As Boolean, ByVal handlesPaint As Boolean, ByVal defaultCancel As Boolean, ByVal container As Boolean)
    value.BorderStyle = 0
    value.VambasIdentify displayName, Index
    Set Surface = value
    Surface.VambasKeyPreview = PreviewKeys
    Surface.VambasHitBehavior = HitBehaviorValue
    Surface.VambasPaletteMode = PaletteModeValue
    Set Surface.VambasPalette = CustomPalette
    Surface.VambasMaskColor = MaskColorValue
    Set Surface.VambasMaskPicture = Mask
    Surface.VambasClipBehavior = ClipBehaviorValue
    Surface.ForeColor = vbButtonText
    HostExtender.VambasAttach value, defaultBinding, canFocus
    If Index < 0 Then
        HostAmbient.VambasAttach value, displayName
    Else
        HostAmbient.VambasAttach value, displayName & "(" & VBA.CStr(Index) & ")"
    End If
    HostParents.VambasAttach value
    value.VambasSiteControl instance, HostExtender, alignable, canFocus, hasDC, handlesPaint, defaultCancel, container
    If hasDC Or handlesPaint Then Set Surface.VambasDrawingFont = HostAmbient.VambasCreateFont()
    If Not (PendingPicture Is Nothing) Then
        Set Surface.VambasSitePicture = PendingPicture
        Set PendingPicture = Nothing
    End If
End Sub

' The site exists before Initialize, but the control cannot use it yet.
Friend Property Let VambasInitializing(ByVal value As Boolean)
    Initializing = value
End Property
Private Sub CheckSite()
    If Initializing Or Surface Is Nothing Then VBA.Err.Raise 398, , "Client Site not available"
End Sub

' The controls that the UserControl's own designer declares.
Public Property Get Controls() As VB.ControlsCollection
    If Children Is Nothing Then Set Children = New VB.ControlsCollection
    Set Controls = Children
End Property

Friend Sub VambasForgetControls()
    Set Children = Nothing
End Sub

' An array element uses the reference that the program may already hold.
Friend Sub VambasUseExtender(ByVal value As VB.VBControlExtender)
    Set HostExtender = value
End Sub

Friend Sub VambasDetach()
    Dim detached As New VB.VBControlExtender
    detached.VambasRelease
    Set HostExtender = detached
    Set Surface = Nothing
End Sub

' References to an array element can outlive its control.
Private Sub Class_Terminate()
    If Not (Surface Is Nothing) Then Surface.VambasForgetDesigner
    If HostExtender.VambasIndex >= 0 Then HostExtender.VambasRelease
End Sub


Friend Sub VambasControlLoaded()
    Surface.VambasControlLoaded
End Sub

Public Property Get EventsFrozen() As Boolean
    EventsFrozen = True
    If Not (Surface Is Nothing) Then EventsFrozen = Surface.VambasEventsFrozen
End Property
Public Property Get AccessKeys() As String
    AccessKeys = Surface.VambasAccessKeys
End Property
Public Property Let AccessKeys(ByVal value As String)
    Surface.VambasAccessKeys = value
End Property

Public Property Get Parent() As Object
    CheckSite
    Set Parent = Surface.VambasParent
End Property
Public Property Get ParentControls() As VBRUN.ParentControls
    CheckSite
    HostParents.VambasCheck
    Set ParentControls = HostParents
End Property
Public Property Get ContainedControls() As VBRUN.ContainedControls
    CheckSite
    If HostChildren Is Nothing Then
        Dim candidate As New VBRUN.ContainedControls
        candidate.VambasAttach Surface
        Set HostChildren = candidate
    End If
    HostChildren.VambasCheck
    Set ContainedControls = HostChildren
End Property
Friend Property Get VambasSurface() As VB.PictureBox
    Set VambasSurface = Surface
End Property
Public Property Get Extender() As VB.VBControlExtender
    Set Extender = HostExtender
End Property
Public Property Get Ambient() As VB.AmbientProperties
    Set Ambient = HostAmbient
End Property

Public Property Get hWnd() As LongPtr
    If Surface Is Nothing Then Exit Property
    hWnd = Surface.hWnd
End Property
Public Property Get ContainerHwnd() As LongPtr
    CheckSite
    ContainerHwnd = Surface.VambasContainerHwnd
End Property
Public Property Get hDC() As LongPtr
    hDC = Surface.hDC
End Property
Public Property Get BackColor() As Long
    BackColor = Surface.VambasBackColor
End Property
Public Property Let BackColor(ByVal value As Long)
    Surface.VambasBackColor = value
End Property
Public Property Get ForeColor() As Long
    ForeColor = Surface.ForeColor
End Property
Public Property Let ForeColor(ByVal value As Long)
    Surface.ForeColor = value
End Property
Public Property Get Appearance() As Integer
    Appearance = Surface.Appearance
End Property
Public Property Let Appearance(ByVal value As Integer)
    If value = Surface.Appearance Then Exit Property
    Surface.Appearance = value
    If value = 0 Then
        Surface.ForeColor = vbWindowText
    Else
        Surface.ForeColor = vbButtonText
    End If
End Property
Public Property Get AutoRedraw() As Boolean
    AutoRedraw = Surface.AutoRedraw
End Property
Public Property Let AutoRedraw(ByVal value As Boolean)
    Surface.AutoRedraw = value
End Property
Public Property Get Image() As VB.StdPicture
    Set Image = Surface.Image
End Property
Public Property Get BackStyle() As Integer
    BackStyle = Surface.VambasBackStyle
End Property
Public Property Let BackStyle(ByVal value As Integer)
    Surface.VambasBackStyle = value
End Property
Public Property Get MousePointer() As Integer
    MousePointer = Surface.VambasMousePointer
End Property
Public Property Let MousePointer(ByVal value As Integer)
    Surface.VambasMousePointer = value
End Property
Public Property Get MouseIcon() As Object
    Set MouseIcon = Surface.VambasMouseIcon
    If MouseIcon Is Nothing Then
        If EmptyMouseIcon Is Nothing Then
            Set EmptyMouseIcon = Surface.VambasEmptySitePicture()
            If EmptyMouseIcon Is Nothing Then Set EmptyMouseIcon = New VB.StdPicture
        End If
        Set MouseIcon = EmptyMouseIcon
    End If
End Property
Public Property Set MouseIcon(ByVal value As Object)
    Set Surface.VambasMouseIcon = value
End Property
Public Property Let MouseIcon(ByVal value As Object)
    Set MouseIcon = value
End Property
Public Property Get Font() As Object
    Dim current As Object
    Set current = Surface.VambasDrawingFont
    If current Is Nothing Then
        Set current = HostAmbient.VambasCreateFont()
        Set Surface.VambasDrawingFont = current
    End If
    Set Font = current
End Property
Public Property Set Font(ByVal value As Object)
    If value Is Nothing Then VBA.Err.Raise 380
    VambasUseFont ' So that the new font counts as a change.
    Set Surface.VambasDrawingFont = value
End Property
Public Property Get Picture() As Object
    Dim current As Object
    If Surface Is Nothing Then
        Set current = PendingPicture
    Else
        Set current = Surface.VambasSitePicture
    End If
    If current Is Nothing Then
        If EmptyPicture Is Nothing Then
            Dim factory As VB.PictureBox
            Set factory = Surface
            If factory Is Nothing Then Set factory = New VB.PictureBox
            Set EmptyPicture = factory.VambasEmptySitePicture()
            If EmptyPicture Is Nothing Then Set EmptyPicture = New VB.StdPicture
        End If
        Set current = EmptyPicture
    End If
    Set Picture = current
End Property
Public Property Set Picture(ByVal value As Object)
    If Surface Is Nothing Then
        Set PendingPicture = value
    Else
        Set Surface.VambasSitePicture = value
    End If
End Property
Public Sub Cls()
    Surface.VambasClearSite
End Sub
Public Sub Size(ByVal Width As Single, ByVal Height As Single)
    Surface.VambasSizeSite Width, Height
End Sub
Public Sub SetFocus()
    HostExtender.SetFocus
End Sub
Public Property Get FontName() As String
    FontName = Font.Name
End Property
Public Property Let FontName(ByVal value As String)
    Dim installed As New VB.StdFont
    installed.VambasChooseName value
    Font.Name = installed.Name
End Property
Public Property Get FontSize() As Single
    FontSize = Font.Size
End Property
Public Property Let FontSize(ByVal value As Single)
    Font.Size = value
End Property
Public Property Get FontBold() As Boolean
    FontBold = Font.Bold
End Property
Public Property Let FontBold(ByVal value As Boolean)
    Font.Bold = value
End Property
Public Property Get FontItalic() As Boolean
    FontItalic = Font.Italic
End Property
Public Property Let FontItalic(ByVal value As Boolean)
    Font.Italic = value
End Property
Public Property Get FontUnderline() As Boolean
    FontUnderline = Font.Underline
End Property
Public Property Let FontUnderline(ByVal value As Boolean)
    Font.Underline = value
End Property
Public Property Get FontStrikethru() As Boolean
    FontStrikethru = Font.Strikethrough
End Property
Public Property Let FontStrikethru(ByVal value As Boolean)
    Font.Strikethrough = value
End Property
Public Property Get FontTransparent() As Boolean
    FontTransparent = Surface.FontTransparent
End Property
Public Property Let FontTransparent(ByVal value As Boolean)
    Surface.FontTransparent = value
End Property
Public Property Let Picture(ByVal value As Object)
    Set Me.Picture = value
End Property
Public Property Let VambasPictureData(ByVal value As String)
    Dim stored As New VB.StdPicture
    stored.VambasLoadData value
    Set Me.Picture = stored
End Property
Public Sub PaintPicture(ByVal Picture As Object, ByVal X1 As Single, ByVal Y1 As Single, Optional ByVal Width1 As Variant, Optional ByVal Height1 As Variant, Optional ByVal X2 As Variant, Optional ByVal Y2 As Variant, Optional ByVal Width2 As Variant, Optional ByVal Height2 As Variant, Optional ByVal Opcode As Variant)
    Surface.PaintPicture Picture, X1, Y1, Width1, Height1, X2, Y2, Width2, Height2, Opcode
End Sub
Public Function TextWidth(ByVal Str As String) As Single
    VambasUseFont
    TextWidth = Surface.TextWidth(Str)
End Function
Public Function TextHeight(ByVal Str As String) As Single
    VambasUseFont
    TextHeight = Surface.TextHeight(Str)
End Function
Public Sub [Print]()
    VambasPrint 4, Empty
End Sub
Public Sub VambasPrint(ByVal kind As Integer, ByVal value As Variant)
    VambasUseFont
    Surface.VambasPrint kind, value
End Sub
' Creates the font if nothing has used it.
Private Sub VambasUseFont()
    If Surface.VambasDrawingFont Is Nothing Then Set Surface.VambasDrawingFont = HostAmbient.VambasCreateFont()
End Sub
Public Property Get CurrentX() As Single
    CurrentX = Surface.CurrentX
End Property
Public Property Let CurrentX(ByVal value As Single)
    Surface.CurrentX = value
End Property
Public Property Get CurrentY() As Single
    CurrentY = Surface.CurrentY
End Property
Public Property Let CurrentY(ByVal value As Single)
    Surface.CurrentY = value
End Property
Public Property Get DrawWidth() As Integer
    DrawWidth = Surface.DrawWidth
End Property
Public Property Let DrawWidth(ByVal value As Integer)
    Surface.DrawWidth = value
End Property
Public Property Get DrawStyle() As Integer
    DrawStyle = Surface.DrawStyle
End Property
Public Property Let DrawStyle(ByVal value As Integer)
    Surface.DrawStyle = value
End Property
Public Property Get DrawMode() As Integer
    DrawMode = Surface.DrawMode
End Property
Public Property Let DrawMode(ByVal value As Integer)
    Surface.DrawMode = value
End Property
Public Property Get FillStyle() As Integer
    FillStyle = Surface.FillStyle
End Property
Public Property Let FillStyle(ByVal value As Integer)
    Surface.FillStyle = value
End Property
Public Property Get FillColor() As Long
    FillColor = Surface.FillColor
End Property
Public Property Let FillColor(ByVal value As Long)
    Surface.FillColor = value
End Property
Public Property Get ScaleMode() As Integer
    ScaleMode = Surface.ScaleMode
End Property
Public Property Let ScaleMode(ByVal value As Integer)
    Surface.ScaleMode = value
End Property
Public Property Get ScaleLeft() As Single
    ScaleLeft = Surface.ScaleLeft
End Property
Public Property Let ScaleLeft(ByVal value As Single)
    Surface.ScaleLeft = value
End Property
Public Property Get ScaleTop() As Single
    ScaleTop = Surface.ScaleTop
End Property
Public Property Let ScaleTop(ByVal value As Single)
    Surface.ScaleTop = value
End Property
Public Property Get ScaleWidth() As Single
    ScaleWidth = Surface.ScaleWidth
End Property
Public Property Let ScaleWidth(ByVal value As Single)
    Surface.ScaleWidth = value
End Property
Public Property Get ScaleHeight() As Single
    ScaleHeight = Surface.ScaleHeight
End Property
Public Property Let ScaleHeight(ByVal value As Single)
    Surface.ScaleHeight = value
End Property
Public Function Point(ByVal X As Single, ByVal Y As Single) As Long
    Point = Surface.Point(X, Y)
End Function
Public Sub VambasDraw(ByVal method As Integer, ByVal flags As Integer, ByVal X1 As Single, ByVal Y1 As Single, ByVal X2 As Single, ByVal Y2 As Single, ByVal color As Long, ByVal startAngle As Single, ByVal endAngle As Single, ByVal aspect As Single)
    Surface.VambasDraw method, flags, X1, Y1, X2, Y2, color, startAngle, endAngle, aspect
End Sub
Private Sub Surface_VambasPaint()
    RaiseEvent Paint
End Sub
Private Sub Surface_VambasAccessKeyPress(ByRef KeyAscii As Integer)
    RaiseEvent AccessKeyPress(KeyAscii)
End Sub
Private Sub Surface_VambasAmbientChanged(ByRef PropertyName As String)
    RaiseEvent AmbientChanged(PropertyName)
End Sub
Public Property Get Width() As Single
    Width = Surface.VambasTwips(2)
End Property
Public Property Let Width(ByVal value As Single)
    Surface.VambasResizeSiteAxis False, value
End Property
Public Property Get Height() As Single
    Height = Surface.VambasTwips(3)
End Property
Public Property Let Height(ByVal value As Single)
    Surface.VambasResizeSiteAxis True, value
End Property
Public Function ScaleX(ByVal distance As Single, Optional ByVal fromScale As Variant, Optional ByVal toScale As Variant) As Single
    ScaleX = ScaleDistance(distance, fromScale, toScale, False)
End Function
Public Function ScaleY(ByVal distance As Single, Optional ByVal fromScale As Variant, Optional ByVal toScale As Variant) As Single
    ScaleY = ScaleDistance(distance, fromScale, toScale, True)
End Function
Private Function ScaleDistance(ByVal distance As Single, ByVal fromScale As Variant, ByVal toScale As Variant, ByVal vertical As Boolean) As Single
    Dim source As Long, target As Long
    source = 8
    target = &H80000000 ' The current scale, whatever ScaleMode says.
    If VBA.IsMissing(fromScale) Then
        If Not VBA.IsMissing(toScale) Then VBA.Err.Raise 448
    Else
        source = VBA.CLng(fromScale)
        If Not VBA.IsMissing(toScale) Then target = VBA.CLng(toScale)
    End If
    ScaleDistance = Surface.VambasScaleDistance(distance, source, target, vertical)
End Function
Public Property Get Enabled() As Boolean
    Enabled = Surface.Enabled
End Property
Public Property Let Enabled(ByVal value As Boolean)
    Surface.Enabled = value
End Property
Public Property Get RightToLeft() As Boolean
    If RightToLeftValue And Not (Surface Is Nothing) Then
        RightToLeft = Surface.VambasSupportsRightToLeft
    End If
End Property
Public Property Let RightToLeft(ByVal value As Boolean)
    RightToLeftValue = value
End Property
Public Sub Refresh()
    Surface.Refresh
End Sub
Friend Sub VambasUseOptionValue()
    OptionValue = True
End Sub
Friend Sub VambasNotifyPropertyChanged(ByVal owner As Object, ByVal PropertyName As String)
Attribute VambasNotifyPropertyChanged.VB_Vambas_Native = True
End Sub
Public Sub PropertyChanged(Optional ByVal PropertyName As String = "")
    RaiseEvent VambasPropertyChanged(PropertyName)
    If Not OptionValue Or Surface Is Nothing Then Exit Sub
    If VBA.LCase$(PropertyName) <> "value" Then Exit Sub
    Dim instance As Object, selected As VB.VambasOptionValue
    On Error GoTo detached
    Set instance = Surface.VambasObject
    On Error GoTo 0
    Set selected = instance
    If Not selected.Selected Then Exit Sub

    Dim container As Object, peer As Object, extenderView As VB.VBControlExtender, other As VB.VambasOptionValue
    Set container = selected.Container
    For Each peer In ParentControls
        If TypeOf peer Is VB.VBControlExtender Then
            Set extenderView = peer
            Set peer = extenderView.Object
        End If
        If Not (peer Is instance) And TypeOf peer Is VB.VambasOptionValue Then
            Set other = peer
            If other.Container Is container Then
                If other.Selected Then other.Selected = False
            End If
        End If
    Next peer
    Exit Sub
detached:
    If VBA.Err.Number <> 398 Then VBA.Err.Raise VBA.Err.Number, VBA.Err.Source, VBA.Err.Description, VBA.Err.HelpFile, VBA.Err.HelpContext
End Sub

Public Property Get OLEDropMode() As Integer
    OLEDropMode = Surface.VambasOLEDropMode
End Property
Public Property Let OLEDropMode(ByVal Value As Integer)
    Surface.VambasOLEDropMode = Value
End Property

Public Sub OLEDrag()
    If Not (Outgoing Is Nothing) Then VBA.Err.Raise 5
    On Error GoTo failed
    Set Outgoing = New VB.DataObject
    Dim Data As VB.DataObject, Effects As Long, Effect As Long
    Set Data = Outgoing
    RaiseEvent OLEStartDrag(Data, Effects)
    If Effects <> 0 Then
        Effect = Surface.VambasOLEDrag(Data, Effects)
        RaiseEvent OLECompleteDrag(Effect)
    End If
    Outgoing.VambasEnd
    Set Outgoing = Nothing
    Exit Sub
failed:
    Dim number As Long, origin As String, description As String, help As String, context As Long
    number = VBA.Err.Number: origin = VBA.Err.Source: description = VBA.Err.Description
    help = VBA.Err.HelpFile: context = VBA.Err.HelpContext
    If Not (Outgoing Is Nothing) Then Outgoing.VambasEnd
    Set Outgoing = Nothing
    VBA.Err.Raise number, origin, description, help, context
End Sub

Private Sub Outgoing_VambasRequest(ByRef Format As Integer)
    Dim Data As VB.DataObject
    Set Data = Outgoing.VambasForRequest
    RaiseEvent OLESetData(Data, Format)
End Sub

Private Sub Surface_VambasOLEFeedback(ByRef Effect As Long, ByRef DefaultCursors As Boolean)
    RaiseEvent OLEGiveFeedback(Effect, DefaultCursors)
End Sub

Private Sub Surface_VambasOLETarget(ByVal handle As LongPtr, ByRef Current As VB.DataObject, ByRef Effect As Long, ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single, ByRef State As Integer, ByVal Dropped As Boolean)
    If Current Is Nothing Then
        Set Current = New VB.DataObject
        Current.VambasAdopt handle
    End If
    Dim Data As VB.DataObject
    Set Data = Current
    If Dropped Then
        RaiseEvent OLEDragDrop(Data, Effect, Button, Shift, X, Y)
    Else
        RaiseEvent OLEDragOver(Data, Effect, Button, Shift, X, Y, State)
    End If
End Sub

Private Sub Surface_VambasClassicTarget(ByVal Sender As Object, ByRef X As Single, ByRef Y As Single, ByRef State As Integer, ByVal Dropped As Boolean)
    Dim Source As VB.Control
    Set Source = Sender
    If Dropped Then
        RaiseEvent DragDrop(Source, X, Y)
    Else
        RaiseEvent DragOver(Source, X, Y, State)
    End If
End Sub
