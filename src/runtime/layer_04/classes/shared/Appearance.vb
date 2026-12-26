Public Property Get Appearance() As Integer
    Appearance = VambasGet(VambasAppearance)
End Property
Public Property Let Appearance(ByVal value As Integer)
    VambasSet VambasAppearance, value
End Property
