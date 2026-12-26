
Public Property Get Enabled() As Boolean
End Property
Public Property Let Enabled(ByVal value As Boolean)
End Property
Private Property Get Control_Enabled() As Boolean
    Control_Enabled = Enabled
End Property
Private Property Let Control_Enabled(ByVal value As Boolean)
    Enabled = value
End Property
