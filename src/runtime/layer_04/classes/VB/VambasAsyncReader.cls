Attribute VB_Vambas_Native = "vb_asyncreader"
Option Explicit

Public Event Progress(ByRef AsyncProp As VB.AsyncProperty)
Public Event Complete(ByRef AsyncProp As VB.AsyncProperty)

Friend Sub Start(ByVal result As VB.AsyncProperty, ByVal target As String, ByVal kind As Long, ByVal name As String, ByVal options As Long)
Attribute Start.VB_Vambas_Native = True
End Sub

Friend Sub Cancel(ByVal name As String)
Attribute Cancel.VB_Vambas_Native = True
End Sub
