package stdlib

import "slices"

// VB library constants are separate from the pinned MS-VBAL VBA inventory.
// Keep these declaration identities stable alongside the VBA catalog IDs.
const (
	VBPixels         MemberID = 449
	VBKeyScrollLock  MemberID = 450
	VBCtrlMask       MemberID = 451
	VBLeftButton     MemberID = 452
	VBRightButton    MemberID = 453
	VBTwips          MemberID = 454
	VBDefault        MemberID = 459
	VBArrow          MemberID = 460
	VBHourglass      MemberID = 461
	VBNoDrop         MemberID = 462
	VBCustom         MemberID = 463
	VBCrosshair      MemberID = 464
	VBIbeam          MemberID = 465
	VBIconPointer    MemberID = 466
	VBSizePointer    MemberID = 467
	VBSizeNESW       MemberID = 468
	VBSizeNS         MemberID = 469
	VBSizeNWSE       MemberID = 470
	VBSizeWE         MemberID = 471
	VBUpArrow        MemberID = 472
	VBArrowHourglass MemberID = 473
	VBArrowQuestion  MemberID = 474
	VBSizeAll        MemberID = 475
	VBPoints         MemberID = 476
	VBCharacters     MemberID = 477
	VBInches         MemberID = 478
	VBMillimeters    MemberID = 479
	VBCentimeters    MemberID = 480
	VBHimetric       MemberID = 481
	VBShiftMask      MemberID = 524
	VBAltMask        MemberID = 525
	VBMiddleButton   MemberID = 526

	VBAsyncTypePicture               MemberID = 624
	VBAsyncTypeFile                  MemberID = 625
	VBAsyncTypeByteArray             MemberID = 626
	VBAsyncReadSynchronousDownload   MemberID = 619
	VBAsyncReadForceUpdate           MemberID = 620
	VBAsyncReadResynchronize         MemberID = 621
	VBAsyncStatusCodeEndDownloadData MemberID = 622
)

var vbConstants = [...]Constant{
	{ID: VBAsyncTypePicture, Owner: "AsyncTypeConstants", Name: "vbAsyncTypePicture", Type: Type{Kind: TypeLong}, Value: number("0")},
	{ID: VBAsyncTypeFile, Owner: "AsyncTypeConstants", Name: "vbAsyncTypeFile", Type: Type{Kind: TypeLong}, Value: number("1")},
	{ID: VBAsyncTypeByteArray, Owner: "AsyncTypeConstants", Name: "vbAsyncTypeByteArray", Type: Type{Kind: TypeLong}, Value: number("2")},
	{ID: VBAsyncReadSynchronousDownload, Owner: "AsyncReadConstants", Name: "vbAsyncReadSynchronousDownload", Type: Type{Kind: TypeLong}, Value: number("1")},
	{ID: VBAsyncReadForceUpdate, Owner: "AsyncReadConstants", Name: "vbAsyncReadForceUpdate", Type: Type{Kind: TypeLong}, Value: number("16")},
	{ID: VBAsyncReadResynchronize, Owner: "AsyncReadConstants", Name: "vbAsyncReadResynchronize", Type: Type{Kind: TypeLong}, Value: number("512")},
	{ID: VBAsyncStatusCodeEndDownloadData, Owner: "AsyncStatusCodeConstants", Name: "vbAsyncStatusCodeEndDownloadData", Type: Type{Kind: TypeLong}, Value: number("6")},
	{ID: VBTwips, Owner: "ScaleModeConstants", Name: "vbTwips", Type: Type{Kind: TypeLong}, Value: number("1")},
	{ID: VBPixels, Owner: "ScaleModeConstants", Name: "vbPixels", Type: Type{Kind: TypeLong}, Value: number("3")},
	{ID: VBPoints, Owner: "ScaleModeConstants", Name: "vbPoints", Type: Type{Kind: TypeLong}, Value: number("2")},
	{ID: VBCharacters, Owner: "ScaleModeConstants", Name: "vbCharacters", Type: Type{Kind: TypeLong}, Value: number("4")},
	{ID: VBInches, Owner: "ScaleModeConstants", Name: "vbInches", Type: Type{Kind: TypeLong}, Value: number("5")},
	{ID: VBMillimeters, Owner: "ScaleModeConstants", Name: "vbMillimeters", Type: Type{Kind: TypeLong}, Value: number("6")},
	{ID: VBCentimeters, Owner: "ScaleModeConstants", Name: "vbCentimeters", Type: Type{Kind: TypeLong}, Value: number("7")},
	{ID: VBHimetric, Owner: "ScaleModeConstants", Name: "vbHimetric", Type: Type{Kind: TypeLong}, Value: number("8")},
	{ID: VBKeyScrollLock, Owner: "KeyCodeConstants", Name: "vbKeyScrollLock", Type: Type{Kind: TypeLong}, Value: number("145")},
	{ID: VBCtrlMask, Owner: "ShiftConstants", Name: "vbCtrlMask", Type: Type{Kind: TypeLong}, Value: number("2")},
	{ID: VBShiftMask, Owner: "ShiftConstants", Name: "vbShiftMask", Type: Type{Kind: TypeLong}, Value: number("1")},
	{ID: VBAltMask, Owner: "ShiftConstants", Name: "vbAltMask", Type: Type{Kind: TypeLong}, Value: number("4")},
	{ID: VBLeftButton, Owner: "MouseButtonConstants", Name: "vbLeftButton", Type: Type{Kind: TypeLong}, Value: number("1")},
	{ID: VBRightButton, Owner: "MouseButtonConstants", Name: "vbRightButton", Type: Type{Kind: TypeLong}, Value: number("2")},
	{ID: VBMiddleButton, Owner: "MouseButtonConstants", Name: "vbMiddleButton", Type: Type{Kind: TypeLong}, Value: number("4")},
	{ID: VBDefault, Owner: "MousePointerConstants", Name: "vbDefault", Type: Type{Kind: TypeLong}, Value: number("0")},
	{ID: VBArrow, Owner: "MousePointerConstants", Name: "vbArrow", Type: Type{Kind: TypeLong}, Value: number("1")},
	{ID: VBHourglass, Owner: "MousePointerConstants", Name: "vbHourglass", Type: Type{Kind: TypeLong}, Value: number("11")},
	{ID: VBNoDrop, Owner: "MousePointerConstants", Name: "vbNoDrop", Type: Type{Kind: TypeLong}, Value: number("12")},
	{ID: VBCustom, Owner: "MousePointerConstants", Name: "vbCustom", Type: Type{Kind: TypeLong}, Value: number("99")},
	{ID: VBCrosshair, Owner: "MousePointerConstants", Name: "vbCrosshair", Type: Type{Kind: TypeLong}, Value: number("2")},
	{ID: VBIbeam, Owner: "MousePointerConstants", Name: "vbIbeam", Type: Type{Kind: TypeLong}, Value: number("3")},
	{ID: VBIconPointer, Owner: "MousePointerConstants", Name: "vbIconPointer", Type: Type{Kind: TypeLong}, Value: number("4")},
	{ID: VBSizePointer, Owner: "MousePointerConstants", Name: "vbSizePointer", Type: Type{Kind: TypeLong}, Value: number("5")},
	{ID: VBSizeNESW, Owner: "MousePointerConstants", Name: "vbSizeNESW", Type: Type{Kind: TypeLong}, Value: number("6")},
	{ID: VBSizeNS, Owner: "MousePointerConstants", Name: "vbSizeNS", Type: Type{Kind: TypeLong}, Value: number("7")},
	{ID: VBSizeNWSE, Owner: "MousePointerConstants", Name: "vbSizeNWSE", Type: Type{Kind: TypeLong}, Value: number("8")},
	{ID: VBSizeWE, Owner: "MousePointerConstants", Name: "vbSizeWE", Type: Type{Kind: TypeLong}, Value: number("9")},
	{ID: VBUpArrow, Owner: "MousePointerConstants", Name: "vbUpArrow", Type: Type{Kind: TypeLong}, Value: number("10")},
	{ID: VBArrowHourglass, Owner: "MousePointerConstants", Name: "vbArrowHourglass", Type: Type{Kind: TypeLong}, Value: number("13")},
	{ID: VBArrowQuestion, Owner: "MousePointerConstants", Name: "vbArrowQuestion", Type: Type{Kind: TypeLong}, Value: number("14")},
	{ID: VBSizeAll, Owner: "MousePointerConstants", Name: "vbSizeAll", Type: Type{Kind: TypeLong}, Value: number("15")},
}

// VBConstants returns independent descriptors for the ambient VB library.
// These constants are available even in projects without native forms.
func VBConstants() []Constant { return slices.Clone(vbConstants[:]) }
