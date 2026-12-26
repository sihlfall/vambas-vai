Attribute VB_Vambas_Native = "vb_stdfont"
Option Explicit

' Font = value without Set assigns the name.
Public Property Get Name() As String
Attribute Name.VB_UserMemId = 0
End Property
Public Property Let Name(ByVal value As String)
Attribute Name.VB_UserMemId = 0
End Property

Public Property Get Size() As Currency
End Property
Public Property Let Size(ByVal value As Currency)
End Property

Public Property Get Charset() As Integer
End Property
Public Property Let Charset(ByVal value As Integer)
End Property

Public Property Get Weight() As Integer
End Property
Public Property Let Weight(ByVal value As Integer)
End Property

Public Property Get Bold() As Boolean
End Property
Public Property Let Bold(ByVal value As Boolean)
End Property

Public Property Get Italic() As Boolean
End Property
Public Property Let Italic(ByVal value As Boolean)
End Property

Public Property Get Underline() As Boolean
End Property
Public Property Let Underline(ByVal value As Boolean)
End Property

Public Property Get Strikethrough() As Boolean
End Property
Public Property Let Strikethrough(ByVal value As Boolean)
End Property

Friend Sub VambasChooseName(ByVal value As String)
Attribute VambasChooseName.VB_Vambas_Native = True
End Sub
