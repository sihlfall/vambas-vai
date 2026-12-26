Attribute VB_Vambas_Native = "vb_picturebox"
Option Explicit
Implements VB.Control
Private VambasEmptyPicture As New VB.StdPicture
Private VambasImage As New VB.StdPicture
Private VambasFont As VB.StdFont
Private VambasTabStop As Boolean
Private VambasTag As String
Public Event VambasResize()
Public Event VambasShow()
Public Event VambasPaint()
Public Event VambasAccessKeyPress(ByRef KeyAscii As Integer)
Public Event VambasAmbientChanged(ByRef PropertyName As String)
Public Event VambasOLETarget(ByVal handle As LongPtr, ByRef Data As VB.DataObject, ByRef Effect As Long, ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single, ByRef State As Integer, ByVal Dropped As Boolean)
Public Event VambasOLEFeedback(ByRef Effect As Long, ByRef DefaultCursors As Boolean)
Public Event VambasClassicTarget(ByVal Sender As Object, ByRef X As Single, ByRef Y As Single, ByRef State As Integer, ByVal Dropped As Boolean)
Public Event Click()
Public Event DblClick()
Public Event Validate(ByRef Cancel As Boolean)
Public Event Change()
Public Event Resize()
Public Event Paint()
' VambasShared MouseEvents FocusEvents OleDropEvents
Public Event VambasMouseDown(ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single)
Public Event VambasMouseMove(ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single)
Public Event VambasMouseUp(ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single)
Public Event VambasClick()
Public Event VambasDblClick()
Public Event VambasKeyDown(ByRef KeyCode As Integer, ByRef Shift As Integer)
Public Event VambasKeyUp(ByRef KeyCode As Integer, ByRef Shift As Integer)
Public Event VambasKeyPress(ByRef KeyAscii As Integer)
Public Event VambasHitTest(ByRef X As Single, ByRef Y As Single, ByRef HitResult As Integer)
Public Event VambasControlInfo(ByRef handled As Boolean, ByRef count As Integer, ByRef table As LongPtr, ByRef flags As Long)
Public Event VambasMnemonic(ByRef handled As Boolean, ByVal window As LongPtr, ByVal message As Long, ByVal key As LongPtr, ByVal data As LongPtr, ByVal shift As Long)

' VambasShared Validation Element Visible Enabled Bounds ToolTip TabIndex Window NoStyle Refresh Help Containers DrawingProperties Scale Drawing Font OleDrop OlePicture OleDrag

Friend Sub VambasAttachBeside(ByVal source As VB.PictureBox)
Attribute VambasAttachBeside.VB_Vambas_Native = True
End Sub
Friend Sub VambasRemoveSurface()
Attribute VambasRemoveSurface.VB_Vambas_Native = True
End Sub
Friend Property Let VambasDesigning(ByVal value As Boolean)
Attribute VambasDesigning.VB_Vambas_Native = True
End Property
Friend Sub VambasForgetDesigner()
Attribute VambasForgetDesigner.VB_Vambas_Native = True
End Sub
Friend Sub VambasForwardFocus()
Attribute VambasForwardFocus.VB_Vambas_Native = True
End Sub
Friend Sub VambasNoClipControls()
Attribute VambasNoClipControls.VB_Vambas_Native = True
End Sub
Friend Property Let VambasKeyPreview(ByVal value As Boolean)
Attribute VambasKeyPreview.VB_Vambas_Native = True
End Property
Friend Property Let VambasHitBehavior(ByVal value As Integer)
Attribute VambasHitBehavior.VB_Vambas_Native = True
End Property
Friend Property Set VambasPalette(ByVal value As Object)
Attribute VambasPalette.VB_Vambas_Native = True
End Property
Friend Property Let VambasPaletteMode(ByVal value As Integer)
Attribute VambasPaletteMode.VB_Vambas_Native = True
End Property
Friend Property Let VambasClipBehavior(ByVal value As Integer)
Attribute VambasClipBehavior.VB_Vambas_Native = True
End Property
Friend Property Let VambasMaskColor(ByVal value As Long)
Attribute VambasMaskColor.VB_Vambas_Native = True
End Property
Friend Property Set VambasMaskPicture(ByVal value As Object)
Attribute VambasMaskPicture.VB_Vambas_Native = True
End Property
Friend Sub VambasEnableHitTest(ByVal windowless As Boolean)
Attribute VambasEnableHitTest.VB_Vambas_Native = True
End Sub

Private Sub Class_Initialize()
    TabStop = True
End Sub

Public Property Get BorderStyle() As Integer
End Property
Public Property Let BorderStyle(ByVal value As Integer)
End Property
Public Property Get Appearance() As Integer
End Property
Public Property Let Appearance(ByVal value As Integer)
End Property
Public Property Get ForeColor() As Long
End Property
Public Property Let ForeColor(ByVal value As Long)
End Property
Public Property Get BackColor() As Long
    BackColor = VambasBackColor
End Property
Public Property Let BackColor(ByVal value As Long)
    VambasBackColor = value
End Property
Public Property Get AutoRedraw() As Boolean
End Property
Public Property Let AutoRedraw(ByVal value As Boolean)
End Property
Public Property Get AutoSize() As Boolean
End Property
Public Property Let AutoSize(ByVal value As Boolean)
End Property
Friend Property Get VambasBackStyle() As Integer
Attribute VambasBackStyle.VB_Vambas_Native = True
End Property
Friend Property Let VambasBackStyle(ByVal value As Integer)
Attribute VambasBackStyle.VB_Vambas_Native = True
End Property
Friend Property Get VambasMousePointer() As Integer
Attribute VambasMousePointer.VB_Vambas_Native = True
End Property
Friend Property Let VambasMousePointer(ByVal value As Integer)
Attribute VambasMousePointer.VB_Vambas_Native = True
End Property
Friend Property Get VambasMouseIcon() As Object
Attribute VambasMouseIcon.VB_Vambas_Native = True
End Property
Friend Property Set VambasMouseIcon(ByVal value As Object)
Attribute VambasMouseIcon.VB_Vambas_Native = True
End Property
Friend Property Get VambasDrawingFont() As Object
Attribute VambasDrawingFont.VB_Vambas_Native = True
End Property
Friend Property Set VambasDrawingFont(ByVal value As Object)
Attribute VambasDrawingFont.VB_Vambas_Native = True
End Property
Friend Property Get VambasOwnerFont() As Object
Attribute VambasOwnerFont.VB_Vambas_Native = True
End Property
Friend Property Get VambasAmbientBackColor() As Long
Attribute VambasAmbientBackColor.VB_Vambas_Native = True
End Property
Friend Property Get VambasAmbientForeColor() As Long
Attribute VambasAmbientForeColor.VB_Vambas_Native = True
End Property
Friend Property Get VambasLocaleID() As Long
Attribute VambasLocaleID.VB_Vambas_Native = True
End Property
Friend Property Get VambasDisplayAsDefault() As Boolean
Attribute VambasDisplayAsDefault.VB_Vambas_Native = True
End Property
Friend Property Get VambasAccessKeys() As String
Attribute VambasAccessKeys.VB_Vambas_Native = True
End Property
Friend Property Let VambasAccessKeys(ByVal value As String)
Attribute VambasAccessKeys.VB_Vambas_Native = True
End Property
Friend Property Get VambasEventsFrozen() As Boolean
Attribute VambasEventsFrozen.VB_Vambas_Native = True
End Property
Friend Sub VambasControlLoaded()
Attribute VambasControlLoaded.VB_Vambas_Native = True
End Sub
Friend Property Get VambasDefault() As Boolean
Attribute VambasDefault.VB_Vambas_Native = True
End Property
Friend Property Let VambasDefault(ByVal value As Boolean)
Attribute VambasDefault.VB_Vambas_Native = True
End Property
Friend Property Get VambasCancel() As Boolean
Attribute VambasCancel.VB_Vambas_Native = True
End Property
Friend Property Let VambasCancel(ByVal value As Boolean)
Attribute VambasCancel.VB_Vambas_Native = True
End Property
Public Sub SetFocus()
End Sub
Public Property Get TabStop() As Boolean
    VambasCheck
    TabStop = VambasTabStop
End Property
Public Property Let TabStop(ByVal value As Boolean)
    VambasSetTabStop value
    VambasTabStop = value
End Property
Public Property Get hDC() As LongPtr
End Property
Public Property Get Image() As VB.StdPicture
    If Not VambasBindImage(VambasImage) Then
        Dim current As New VB.StdPicture
        VambasBindImage current
        Set VambasImage = current
    End If
    Set Image = VambasImage
End Property
Private Function VambasBindImage(ByVal value As VB.StdPicture) As Boolean
Attribute VambasBindImage.VB_Vambas_Native = True
End Function
Public Property Get Picture() As Object
    Set Picture = VambasPicture()
    If Picture Is Nothing Then Set Picture = VambasEmptyPicture
End Property
Private Function VambasPicture() As Object
Attribute VambasPicture.VB_Vambas_Native = True
End Function
Public Property Set Picture(ByVal value As Object)
End Property
Public Property Let Picture(ByVal value As Object)
    Set Picture = value
End Property
Friend Property Let VambasPictureData(ByVal value As String)
    Dim picture As New VB.StdPicture
    picture.VambasLoadData value
    Set Me.Picture = picture
End Property
Friend Sub VambasHideRuntime()
Attribute VambasHideRuntime.VB_Vambas_Native = True
End Sub
Friend Sub VambasSizeSite(ByVal Width As Single, ByVal Height As Single)
Attribute VambasSizeSite.VB_Vambas_Native = True
End Sub
Friend Sub VambasResizeSiteAxis(ByVal Vertical As Boolean, ByVal Value As Single)
Attribute VambasResizeSiteAxis.VB_Vambas_Native = True
End Sub
Friend Sub VambasClearSite()
Attribute VambasClearSite.VB_Vambas_Native = True
End Sub
Friend Function VambasEmptySitePicture() As Object
Attribute VambasEmptySitePicture.VB_Vambas_Native = True
End Function
Friend Property Get VambasSitePicture() As Object
Attribute VambasSitePicture.VB_Vambas_Native = True
End Property
Friend Property Set VambasSitePicture(ByVal Value As Object)
Attribute VambasSitePicture.VB_Vambas_Native = True
End Property
Friend Sub VambasSiteControl(ByVal instance As Object, ByVal extender As Object, ByVal alignable As Boolean, ByVal canFocus As Boolean, ByVal hasDC As Boolean, ByVal handlesPaint As Boolean, ByVal defaultCancel As Boolean, ByVal container As Boolean)
Attribute VambasSiteControl.VB_Vambas_Native = True
End Sub
Friend Sub VambasSetFocus()
Attribute VambasSetFocus.VB_Vambas_Native = True
End Sub
Private Sub VambasSetTabStop(ByVal value As Boolean)
Attribute VambasSetTabStop.VB_Vambas_Native = True
End Sub
Friend Property Get VambasAlign() As Integer
Attribute VambasAlign.VB_Vambas_Native = True
End Property
Friend Property Let VambasAlign(ByVal value As Integer)
Attribute VambasAlign.VB_Vambas_Native = True
End Property
Friend Sub VambasMove(ByVal Left As Single, ByVal Top As Single, ByVal Width As Single, ByVal Height As Single, ByVal count As Integer)
Attribute VambasMove.VB_Vambas_Native = True
End Sub
Friend Function VambasGetBound(ByVal field As Integer) As Single
Attribute VambasGetBound.VB_Vambas_Native = True
End Function
Friend Function VambasTwips(ByVal field As Integer) As Long
Attribute VambasTwips.VB_Vambas_Native = True
End Function
Friend Sub VambasSetBound(ByVal field As Integer, ByVal value As Single, Optional ByVal inTwips As Boolean = False)
Attribute VambasSetBound.VB_Vambas_Native = True
End Sub
Friend Sub VambasSetVisible(ByVal value As Boolean)
Attribute VambasSetVisible.VB_Vambas_Native = True
End Sub
Friend Property Get VambasToolTipText() As String
Attribute VambasToolTipText.VB_Vambas_Native = True
End Property
Friend Property Let VambasToolTipText(ByVal value As String)
Attribute VambasToolTipText.VB_Vambas_Native = True
End Property
Friend Property Get VambasHelpContextID() As Long
Attribute VambasHelpContextID.VB_Vambas_Native = True
End Property
Friend Property Let VambasHelpContextID(ByVal value As Long)
Attribute VambasHelpContextID.VB_Vambas_Native = True
End Property
Friend Sub VambasZOrder(ByVal position As Integer)
Attribute VambasZOrder.VB_Vambas_Native = True
End Sub
Friend Function VambasSupportsRightToLeft() As Boolean
Attribute VambasSupportsRightToLeft.VB_Vambas_Native = True
End Function
Friend Property Get VambasOLEDropMode() As Integer
Attribute VambasOLEDropMode.VB_Vambas_Native = True
End Property
Friend Property Let VambasOLEDropMode(ByVal Value As Integer)
Attribute VambasOLEDropMode.VB_Vambas_Native = True
End Property
Friend Function VambasOLEDrag(ByVal Data As Object, ByVal Effects As Long) As Long
Attribute VambasOLEDrag.VB_Vambas_Native = True
End Function
Friend Property Get VambasDragMode() As Integer
Attribute VambasDragMode.VB_Vambas_Native = True
End Property
Friend Property Let VambasDragMode(ByVal Value As Integer)
Attribute VambasDragMode.VB_Vambas_Native = True
End Property
Friend Property Get VambasDragIcon() As Object
Attribute VambasDragIcon.VB_Vambas_Native = True
End Property
Friend Property Set VambasDragIcon(ByVal Value As Object)
Attribute VambasDragIcon.VB_Vambas_Native = True
End Property
Friend Sub VambasDrag(ByVal Action As Integer)
Attribute VambasDrag.VB_Vambas_Native = True
End Sub
Friend Property Get VambasParent() As Object
Attribute VambasParent.VB_Vambas_Native = True
End Property
' The control's own Visible property, whether or not the form is on screen.
Friend Property Get VambasContainerScaleMode() As Integer
Attribute VambasContainerScaleMode.VB_Vambas_Native = True
End Property
Friend Property Get VambasContainerHwnd() As LongPtr
Attribute VambasContainerHwnd.VB_Vambas_Native = True
End Property
Friend Property Get VambasBackColor() As Long
Attribute VambasBackColor.VB_Vambas_Native = True
End Property
Friend Property Let VambasBackColor(ByVal value As Long)
Attribute VambasBackColor.VB_Vambas_Native = True
End Property
Friend Property Get VambasObject() As Object
Attribute VambasObject.VB_Vambas_Native = True
End Property

' The controls inside source are not copied.
Friend Sub VambasLoadFrom(ByVal source As VB.PictureBox, ByVal tabPosition As Integer)
    VambasClone source
    OLEDropMode = source.OLEDropMode
    OLEDragMode = source.OLEDragMode
    TabIndex = tabPosition
    VambasTabStop = source.TabStop
    VambasTag = source.Tag
    If Not (source.VambasOwnFont Is Nothing) Then VambasCopyFont Font, source.VambasOwnFont
End Sub
Friend Sub VambasUnload()
    VambasRemove
    Set VambasFont = Nothing
End Sub
