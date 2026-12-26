Attribute VB_Vambas_Native = "vb_application"
Attribute VB_Vambas_ProgID = "Vambas.Environment"
Option Explicit
Private Const AppDefaultTitle As String = "Project"
Private Const AppMajor As Integer = 1
Private Const AppMinor As Integer = 0
Private Const AppRevision As Integer = 0

Private Sub Class_Initialize()
    InitializeTitle AppDefaultTitle
End Sub

Private Sub InitializeTitle(ByVal value As String)
Attribute InitializeTitle.VB_Vambas_Native = True
End Sub

Public Property Get hInstance() As LongPtr
End Property

Public Property Get ThreadID() As Long
End Property

Public Property Get PrevInstance() As Boolean
End Property

Public Property Get LogMode() As Long
    LogMode = 1
End Property

Public Property Get Path() As String
End Property

Public Property Get EXEName() As String
End Property

Public Property Get Major() As Integer
    Major = AppMajor
End Property

Public Property Get Minor() As Integer
    Minor = AppMinor
End Property

Public Property Get Revision() As Integer
    Revision = AppRevision
End Property

Public Property Get Title() As String
End Property

Public Property Let Title(ByVal value As String)
End Property
