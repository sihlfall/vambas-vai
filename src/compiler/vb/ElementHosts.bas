' UserControls that run Initialize. Load and Unload reach the arrays of the
' others through the form. Not an application API.
Option Explicit
Private Hosts As VBA.Collection

Public Sub VambasBeginHost(ByVal host As VB.VambasControlGroup)
    If Hosts Is Nothing Then Set Hosts = New VBA.Collection
    Hosts.Add host
End Sub

Public Sub VambasEndHost()
    Hosts.Remove Hosts.Count
End Sub

Public Function VambasChangeHostElement(ByVal element As Object, ByVal loading As Boolean) As Boolean
    Dim host As VB.VambasControlGroup
    If Hosts Is Nothing Then Exit Function
    For Each host In Hosts
        If host.ChangeElement(element, loading, Nothing, Nothing) Then
            VambasChangeHostElement = True
            Exit Function
        End If
    Next
End Function
