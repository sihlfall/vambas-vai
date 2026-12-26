Attribute VB_Vambas_Native = "vb_vambasolesite"
Option Explicit
' Connects the OLE drags and drops of a standard control with its class, which
' creates the DataObject of a drag and raises the events of VB6.
Public Event Target(ByVal handle As LongPtr, ByRef Current As VB.DataObject, ByRef Effect As Long, ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single, ByRef State As Integer, ByVal Dropped As Boolean)
' The user starts an automatic drag.
Public Event Start()
Public Event Feedback(ByRef Effect As Long, ByRef DefaultCursors As Boolean)

Friend Function VambasMode(ByVal control As Object) As Integer
Attribute VambasMode.VB_Vambas_Native = True
End Function
Friend Sub VambasSetMode(ByVal control As Object, ByVal value As Integer)
Attribute VambasSetMode.VB_Vambas_Native = True
End Sub
Friend Function VambasDragMode(ByVal control As Object) As Integer
Attribute VambasDragMode.VB_Vambas_Native = True
End Function
Friend Sub VambasSetDragMode(ByVal control As Object, ByVal value As Integer)
Attribute VambasSetDragMode.VB_Vambas_Native = True
End Sub
' False if there is nothing to drag.
Friend Function VambasDrag(ByVal control As Object, ByVal Data As Object, ByVal Effects As Long, ByRef Effect As Long) As Boolean
Attribute VambasDrag.VB_Vambas_Native = True
End Function
' The place in the text of a text box, from 0.
Friend Function VambasPosition(ByVal control As Object, ByVal X As Single, ByVal Y As Single) As Long
Attribute VambasPosition.VB_Vambas_Native = True
End Function
