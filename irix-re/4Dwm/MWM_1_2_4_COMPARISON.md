# 4Dwm against mwm 1.2.4

Made by comparing two programs, function by function: the IRIX 6.5 4Dwm (which says "Based on OSF/Motif 1.2.4") and an
unstripped mwm that says "OSF/Motif mwm 1.2.4 Release".  Compared were the names and which functions each one calls, not
the instructions: "same calls" is a hint for MWM-BASE, not a proof (see UPSTREAM.md, rules 2 and 3).

| | functions |
|---|---|
| in mwm 1.2.4 | 542 |
| of these in 4Dwm under the same name | 490 |
| - with the same calls | 424 |
| - with different calls | 66 |
| only in 4Dwm (named ones) | 579 |

A call that the compiler of one side has put inline is not counted as a difference when the inlined function makes it.

## Different calls

"SGI" are functions that only 4Dwm has.

| function | file in mwm | new calls, SGI | other new calls | calls that are gone |
|---|---|---|---|---|
| BevelMaximizeButton | WmCDecor.c | DRBevelRectangle DRBevelRectangleInvert |  |  |
| BevelMinimizeButton | WmCDecor.c | DRBevelRectangle2 |  |  |
| BevelSystemButton | WmCDecor.c | DRBevelRectangle |  |  |
| ConstructFrame | WmCDecor.c | CreateTitleWindow |  |  |
| DepressGadget | WmCDecor.c | BevelSys | FrameExposureProc |  |
| DrawWindowTitle | WmCDecor.c | WmDrawXmStringLeft |  |  |
| GenerateFrameDisplayLists | WmCDecor.c | BevelSys NewBevelRectangle NewStretcherCorner QuickSideBevel |  |  |
| CheckButtonPressBuiltin | WmCEvent.c | F_Quit_App |  |  |
| HandleCPropertyNotify | WmCEvent.c | FixMwmHintsChange Process4DwmHints lpGetCommandProperty xraAddApp xraClientDestroyed | ProcessMwmHints |  |
| HandleClientMessage | WmCEvent.c | strtofunc |  |  |
| HandleEventsOnSpecialWindows | WmCEvent.c | CheckRoomsClientMessage dynamicMenusHandleEvent strtofunc |  |  |
| WmDispatchClientEvent | WmCEvent.c |  | XDeleteContext |  |
| PlaceWindowInteractively | WmCPlace.c |  | UnpostMenu WmInstallColormap XMapRaised |  |
| ResetColormapData | WmColormap.c |  | XFindContext |  |
| WmXtErrorHandler | WmError.c |  |  | Warning |
| WmDispatchMenuEvent | WmEvent.c | F_Quit_App |  |  |
| WmDispatchWsEvent | WmEvent.c | bgPropertyChanged strtofunc xrprHandleRequests |  |  |
| ConfirmAction | WmFeedback.c | CenterAtPointer ConfirmBehaviorAction |  |  |
| ShowFeedbackWindow | WmFeedback.c |  | WmInstallColormap XMapRaised |  |
| ShowWaitState | WmFeedback.c |  | XParseColor |  |
| DeFrameClient | WmFunction.c |  | SetWMState |  |
| Do_Lower | WmFunction.c | StackApp |  |  |
| Do_Quit_Mwm | WmFunction.c | Really_Do_Quit_Mwm SendSaveYourself |  |  |
| Do_Raise | WmFunction.c | StackApp |  |  |
| ReBorderClient | WmFunction.c |  | SetWMState |  |
| RestartWm | WmFunction.c | Really_RestartWm SendSaveYourself |  |  |
| MakeIcon | WmIDecor.c | MakeIconWindow |  |  |
| RealizeIconBox | WmIconBox.c |  | XChangeProperty XCreateWindow XFlush XSetWMColormapWindows |  |
| BitmapPathName | WmImage.c | CheckPath |  |  |
| InitWmGlobal | WmInitWs.c | ColorWorkspaceCursors InitRooms LaunchAutoApps LoadIntlResources MakeRoomsAtoms ProcessExtraShadows ProcessPointerColorResources SetTellWm bgInit smInitialize | AddWmTimer XInternAtoms XkbIgnoreExtension |  |
| MakeXorGC | WmInitWs.c | find_overlay_vis | XCreateWindow |  |
| SetupWmWorkspaceWindows | WmInitWs.c |  | XInternAtom |  |
| FreeClientFrame | WmManage.c |  | XFreeGC |  |
| ReManageDialog | WmManage.c |  | ProcessNewConfiguration XQueryPointer |  |
| UnManageWindow | WmManage.c | xraClientDestroyed |  |  |
| WithdrawDialog | WmManage.c | xraClientDestroyed |  |  |
| WithdrawWindow | WmManage.c | RemoveFromReserveList uFree | XFindContext XFreeGC |  |
| CreateMenuWidget | WmMenu.c | registerDynamicMenu updateMenu | XmCreateLabelGadget |  |
| PostMenu | WmMenu.c |  | WmInstallColormap |  |
| SetupWmICCC | WmProtocol.c |  | XInternAtoms |  |
| TimeoutProc | WmProtocol.c | SaveSession SendSaveYourself | AddWmTimer |  |
| GetHighlightGC | WmResource.c |  | XCreateGC |  |
| CancelFrameConfig | WmWinConf.c |  | SendConfigureNotify |  |
| CompleteFrameConfig | WmWinConf.c | lpPutIconXY |  |  |
| DrawOutline | WmWinConf.c |  | XSync |  |
| MoveOpaque | WmWinConf.c | SendOpaqueConfigureNotify |  |  |
| ProcessNewConfiguration | WmWinConf.c | xraClientMovedResized xraForceClient |  |  |
| StartClientMove | WmWinConf.c |  | WmInstallColormap XMapRaised XSync |  |
| StartResizeConfig | WmWinConf.c |  | WmInstallColormap XMapRaised XSync |  |
| UndoGrabs | WmWinConf.c |  | SetColormapFocus XUnmapWindow |  |
| ConfigureNewState | WmWinState.c | xraClientMovedResized |  |  |
| SetClientWMState | WmWinState.c | xraStateChanged |  |  |
| ShowIconForMinimizedClient | WmWinState.c | lpPutIconXY |  |  |
| GetBitmapIndex | ? | ReadSGIImageFile |  |  |
| GetClientInfo | ? | GetClientAppearanceData | XtCalloc |  |
| GetWmClientInfo | ? | GetClientAppearanceData | InitCColormapData WmGetWindowAttributes |  |
| InitClientPlacement | ? | xraAddApp |  |  |
| InitWmScreen | ? |  | XtRealizeWidget XtShellStrings |  |
| MakeAppearanceResources | ? |  | XmGetPixmapByDepth |  |
| MakeCachedIconPixmap | ? | MakeSGIIconPixmap |  |  |
| ManageWindow | ? | ProcessSGIDeskList UpdateIconGrid xraClientMovedResized xraForceClientDefault | GetClientUnderPointer SetColormapFocus XFindContext |  |
| ProcessClientResources | ? | SetSGIClientResourceValues |  |  |
| ProcessColormapList | ? |  | XFlush |  |
| ProcessScreenResources | ? | GetIconVisualAndColormap GetOverlayProperty SetSGIScreenResourceValues | MWarning XtCreatePopupShell |  |
| ProcessWmHints | ? | Read4DwmHints | XDeleteContext XDestroyWindow XtFree XtMalloc |  |
| ProcessWmResources | ? | SetSGIGlobalResourceValues |  |  |

## Same calls

```
ActivateCallback AddClientToList AddEntryToList AddNewBox AddTransient AddWmResourceConverters AddWmTimer AdjustPos
AdoptClient AdoptInitialClients AllocateFrameDisplayLists AllocateGadgetRectangles AllocateRList AutoResetKeyFocus
BaseWinExposureProc BaseWindowHeight BaseWindowWidth BaseWindowX BaseWindowY BevelDepressedRectangle BevelRectangle
ButtonStateBit CalculateGravityOffset CancelCB ChangeActiveIconboxIconText CheckButtonReleaseBuiltin
CheckEatButtonRelease CheckForButtonAction CheckForKeyFocus CheckIconBoxResize CheckIconBoxSize
CheckIfClientObscuredByAny CheckIfClientObscuring CheckIfClientObscuringAny CheckIfObscuring CheckTerminalSeparator
CheckVisualPlace ClearDirtyStackEntry ClearFocusIndication ClientToFrame ComputeGadgetRectangles ConfigCursor CopyArgv
CornerHeight CornerWidth CountFrameRectangles CountTransientChildren CreateActiveIconTextWindow CreateStretcherWindows
CvtIconPlaceToPosition CvtIconPositionToPlace DecStrToL DeleteClientFromList DeleteClientWmTimers DeleteEntryFromList
DeleteFullAppModalChildren DeleteIconFromBox DeleteIconInfo DeleteTransient DetermineActiveScreen DoExplicitSelectGrab
DoFeedback DoGrabs DoPlacement Do_Focus_Key Do_Restart Do_Set_Behavior DrawIconTitle DrawStringInBox EatButtonRelease
ExpandVirtualSpace ExtendIconList ExtendRList F_Beep F_Circle_Down F_Circle_Up F_Exec F_Focus_Color F_Focus_Key F_Kill
F_Lower F_Maximize F_Menu F_Minimize F_Move F_Next_Cmap F_Next_Key F_Nop F_Normalize F_Normalize_And_Raise F_Pack_Icons
F_Pass_Key F_Post_SMenu F_Prev_Cmap F_Prev_Key F_Quit_Mwm F_Raise F_Raise_Lower F_Refresh F_Refresh_Win F_Resize
F_Restart F_Restore F_Restore_And_Raise F_Screen F_Send_Msg F_Separator F_Set_Behavior F_Title FindClientNameMatch
FindClientPlacement FindColormap FindIconPlace FindLastTransientTreeFocus FindNextTFocusInSeq FindPrevTFocusInSeq
FindSecondToTopTransient FindTransientFocus FindTransientOnTop FindTransientTreeLeader FixFrameValues
FixWindowConfiguration FixWindowSize FixupFullAppModalCounts FlashOutline FocusNextTransient FocusNextWindow
FocusPrevTransient FocusPrevWindow FopenConfigFile ForceColormapFocus ForceLowerWindow ForceOnScreen ForceRaiseWindow
FrameExposureProc FrameHeight FrameToClient FrameWidth FrameWindow FrameX FrameY FreeCustomMenuSpec FreeIcon
FreeMenuItem FreeRList GadgetID GetAppearanceGCs GetClientUnderPointer GetClipDimensions GetConfigEvent GetDepressInfo
GetFramePartInfo GetFunctionTimestamp GetIconBoxIconRootXY GetIconBoxMenuItems GetIconDimensions GetIconTitleBox
GetMwmHints GetMwmInfo GetMwmMenuItems GetNextIconPlace GetNextLine GetNormalHints GetParentWindow GetScreenForWindow
GetString GetSystemMenuPosition GetTextBox GetTimestamp GetWMState GrabWin HandleCButtonPress HandleCButtonRelease
HandleCColormapNotify HandleCConfigureRequest HandleCEnterNotify HandleCFocusIn HandleCFocusOut HandleCKeyPress
HandleCLeaveNotify HandleCMotionNotify HandleCShapeNotify HandleClientFrameMove HandleClientFrameResize
HandleEventsOnClientWindow HandleIconBoxButtonMotion HandleIconBoxButtonPress HandleIconBoxIconKeyPress
HandleIconButtonPress HandleKeyPress HandlePlacementButtonEvent HandlePlacementKeyEvent HandlePlacementMotionEvent
HandleResizeKeyPress HandleWsButtonPress HandleWsButtonRelease HandleWsConfigureRequest HandleWsEnterNotify
HandleWsFocusIn HandleWsKeyPress HandleWsLeaveNotify HideActiveIconText HideFeedbackWindow IconActivateCallback
IconExposureProc IconScrollVisibleCallback IconVisible IdentifyEventContext IdentifyFramePart InitCColormapData
InitClientDecoration InitColormapFocus InitCursorInfo InitEventHandling InitIconBox InitIconPlacement InitIconSize
InitKeyboardFocus InitScreenNames InitTitleBarHeight InitWmDisplayEnv InitWmWorkspace InitWorkspaceColormap
InitializeClientData InitializeIconBoxData InsertIconInfo InsertIconIntoBox InsertPosition IsRepeatedKeyEvent
LowerBorderWidth MWarning MakeBulletinBoard MakeCachedLabelPixmap MakeClientIconPixmap MakeFadeIconGC MakeIconBox
MakeIconPixmap MakeIconShadows MakeMenu MakeNamedIconPixmap MakeScrolledWindow MakeShell MakeShrinkWrapIconsGC
MakeSystemMenu MakeTransientWindowList MakeWmFunctionResources MakeWorkspaceCursors MapClientWindows MapIconBoxes
MarkModalSubtree MarkModalTransient MoveActiveIconText MoveEntryInList MoveIconInfo MoveOutline NextToken PWarning
PackIconBox PackRootIcons PaintActiveIconText PaintFeedbackWindow ParseBtnEvent ParseButtonStr ParseKeyEvent
ParseKeyStr ParseMwmMenuStr ParseWmFunction PlaceFrameOnScreen PlaceIconOnScreen PopGadgetOut
ProcessAppearanceResources ProcessButtonGrabOnClient ProcessClickBPress ProcessClickBRelease ProcessCommandLine
ProcessGlobalScreenResources ProcessMotifBindings ProcessMotifWmInfo ProcessMwmHints ProcessMwmMessages
ProcessScreenListResource ProcessWmClass ProcessWmColormapWindows ProcessWmFile ProcessWmIconTitle ProcessWmNormalHints
ProcessWmProtocols ProcessWmTransientFor ProcessWmWindowTitle ProcessWorkspaceResources PullExposureEvents PushGadgetIn
PutBoxInIconBox PutBoxOnScreen PutTransientBelowSiblings PutTransientOnTop QuitWmSignalHandler ReGrabPointer
RealignIconList RedisplayIconTitle RegenerateClientFrame RepairFocus ReparentIconWindow ResetArrowButtonIncrements
ResetExplicitSelectHandling ResetIconBoxMaxSize ResetWithdrawnFocii ResizeType RestackTransients
RestackTransientsAtWindow RestoreTransients SaveMenuAccelerators ScanAlphanumeric ScanWhitespace SendClientMsg
SendClientOffsetMessage SendConfigureNotify SetClientOffset SetClientState SetClientStateWithEventMask SetColormapFocus
SetFocusIndication SetFrameInfo SetFrameShape SetGeometry SetGranularity SetIconBoxInfo SetKeyboardFocus SetMwmInfo
SetNewBounds SetOutline SetPointerPosition SetPointerResizePart SetStdClientResourceValues SetStdGlobalResourceValues
SetStdScreenResourceValues SetWMState SetupCButtonBindings SetupClientIconWindow SetupDefaultResources SetupKeyBindings
SetupPlacement SetupSystemModalState SetupWmSignalHandlers ShowActiveClientFrame ShowActiveIcon ShowActiveIconText
ShowClientIconState ShowInactiveClientFrame ShowInactiveIcon SimilarAppearanceData StackTransientWindow StackWindow
StartClientResize StartInteractiveSizing StretcherCorner StringsAreEqual SyncModifierStrings TitleTextHeight ToLower
TraversalOff TraversalOn UnMarkModalTransient UndoSystemModalState UnmapCallback UnpostMenu UpdateAndDrawResize
UpdateFeedbackInfo UpdateFeedbackText UpdateIncrements UpperBorderWidth Warning WindowIsOnScreen
WithdrawTransientChildren WmCvtStringToCDecor WmCvtStringToCFocus WmCvtStringToCFunc WmCvtStringToIDecor
WmCvtStringToIPlace WmCvtStringToKFocus WmCvtStringToShowFeedback WmCvtStringToSize WmCvtStringToUsePPosition
WmDrawString WmDrawXmString WmGetWindowAttributes WmInitErrorHandler WmInstallColormap WmMalloc WmRealloc
WmXErrorHandler WmXIOErrorHandler WmXmStringToString WmXtWarningHandler XBorderIsShowing _WmABackgroundDefault
_WmABackgroundPixmapDefault _WmABottomShadowColorDefault _WmAForegroundDefault _WmATopShadowColorDefault
_WmATopShadowPixmapDefault _WmBackgroundDefault _WmBackgroundPixmapDefault _WmBottomShadowColorDefault
_WmFocusAutoRaiseDefault _WmForegroundDefault _WmGetDefaultColors _WmGetDynamicDefault _WmIconImageBDefault
_WmIconImageBSCDefault _WmIconImageBSPDefault _WmIconImageFDefault _WmIconImageTSCDefault _WmIconImageTSPDefault
_WmMatteBDefault _WmMatteBSCDefault _WmMatteBSPDefault _WmMatteFDefault _WmMatteTSCDefault _WmMatteTSPDefault
_WmMultiClickTimeDefault _WmTopShadowColorDefault _WmTopShadowPixmapDefault main
```

## In mwm 1.2.4, not found in 4Dwm by name

```
AdjustPBs FindSomeReasonableClient GetEventInverseMask GetNumLockMask LookupModifier ManagedRoot OkCB ParseButtonSet
ParseContext ParseEvent ParseEventType ParseImmed ParseKeySet ParseKeySym ParseMenuItems ParseMenuSet ParseModifiers
ParseScreensArgument ParseWmAccelerator ParseWmFuncGrpArg ParseWmFuncMaybeStrArg ParseWmFuncNbrArg ParseWmFuncNoArg
ParseWmFuncStrArg ParseWmLabel ParseWmMnemonic ProcessAccelText ProcessEvents SCO_CFopen SavePBInfo SendSyncSignal
SetupWindowStateWithEventMask StrToHex StrToNum StrToOct UnmapClients WmFontListFontHeight WmICCCMToXmString
WmWarningDialog WmWarningOK_CB Wmgetpath _cerror _vfork stat vfork wmq_add_xid wmq_bump_xids wmq_convert
wmq_convert_all_clients wmq_done wmq_list_subtree wmq_lose
```

Many of these are the parsers of WmResParse.c, which are static and have probably lost their names.  Some look like additions of
the vendor of that mwm (wmq_*, SCO_CFopen).

## Only in 4Dwm, in the order of the program

```
CreateTitleWindow Really_Do_Quit_Mwm F_TellDesktop QuickSideBevel BevelSys DRBevelRectangle DRBevelRectangle2
NewBevelRectangle NewStretcherCorner WmDrawXmStringLeft UpdateIconGrid PutInReserveList find_overlay_vis
ColorWorkspaceCursors SetTellWm GetOverlayProperty ProcessPointerColorResources MidShadowsDit ProcessExtraShadows
rgb_to_hsv LazyEvaluationOfGeometry xraStateChanged ProcessSGIDeskList xrgenCleanUp AddARoomNameProperty
RoomAppProperty AppProperty MakeRoomsAtoms InitRooms GetAppWindow ProcessSGIDeskHints StackApp CreateRoomAppAtoms
xraAppUpdate xraAddApp xraUpdateAppProp xraClientDestroyed RemoveAppAtom GetAppAtom xraForceClientDefault xrnGetName
SetRoomsInfo xrpSetCurrent _xrpAddRoom xrpUpdateAllRooms xrrRoomFeedback xruGetPropertyString GetGeometry smFindName
xraClientMovedResized xrgenInit xruiFindDefaultRoom xrpfLoadFile xrnNoteAppName xrpSetHomeProperty GetHost lpGetIconY
lpGetIconX ActiveXApp GetCommandProperty lpGetCommandProperty UpdateApp lpPutIconXY smInitialize
GetClientAppearanceData appIsPermanent appIsActive appSetUpdateFunc appName appRemoveAllRoomStates appGetOutputPriv
appIterate appSetOutputPriv appSetPermanence appGetRoomState appGetDefault appSetDefault appCreate appText appDestroy
appSetRoomState appSetSameInAllRooms appMayHaveRoomStates appGetCurrent appSetCurrent ActiveAppsIterate AppStateChanged
AppsEndIterator _AppsInitIter _AppsIterNext SetAppPermanence GetApp AppActivated AppDeactivated
asSelectedRealMatchProfile asProfileCorrectWRTReal asBolts asRealMatchesProfile asLooseBolts asFullySame asLegalProfile
asLegalReal asSelectedSame asSelectedProfileCorrectWRTReal asFlags asDestroy asDupFully asGetScreenValues
asSetScreenSize asCreate asWinState asChangeSelected asValues asCopyRealToProfile asCopyFully _main
__process_needed_destructions__Gv _fini __start dynamicMenuWidget updateMenu dynamicMenusHandleEvent
registerDynamicMenu _htInitIter htEndIterator htRemove htCreate htLookup htAdd _htIterNext lLookup lRemoveAll lRemove
lStore _lInsertCell lIterate lNItems lDestroy lCreate lprPut lprLoadFile lprInit lprDestroy lprGet lprSetAutoSave
lprComputeDefaults lprGetApp nprGetName nprLookupFunction nprSetChanger nprSetResolver profileForApp profileForRoom
profileForAppDestroy profilesIterateRooms profileRead _profilesRemoveName _profilesIterate parserAppendState
parserCreateState parserCreateGeom parserCreateNamedState parserCreateWinState yylex parserUseString parserUseGeom
parserRoomProfile parserAppProfile yyparse scanUseString scanPeekString scanToken scannableClose scannableOpen
scannableSetTokens scanSetState scanUseState scanSetString GetIconVisualAndColormap roomName roomActivate
roomGetVisibility stackInsertCell stackCreate stackDeleteCell roomSetPrivate roomGetPrivate roomCreate roomText
roomManageApp roomUnmanageApp roomAppRealStateChanged roomIsVisible roomSetVisibility stackLookup _RoomsIterNext
SetDefaultRoomFinder CreateRoom LookupRoom NumberOfRooms _RoomsInitIter GetCurrentRoom SwitchToRoom RoomsEndIterator
SetDefaultRoomFeedback LoadIntlResources genCompareStringKey genHashString genFreeData stGetTokenIfExists stGetToken
stGetString stText stInit stAddString uFree uStringDup uReadDelimitedString uCalloc uAlloc uRealloc
findBgSave__6BgFileGPc deleteDeskString__6BgFileGPc __ct__6BgFileGP10_WidgetRec updateDeskString__6BgFileGPcT1
getDeskString__6BgFileGPc updateDeskStpForScreen__6BgFileGPcP14StringToPixmapi getDeskStpForScreen__6BgFileGPci
FreeClientFrameRLists FixMwmHintsChange ConfirmBehaviorAction CenterAtPointer F_Minimize_All F_Quit_App F_Normalize_All
Really_RestartWm F_Lower_Icons F_AutoSave SaveSession F_EndSession Really_EndSession F_ForceRestart SendSaveYourself
F_ExplicitSave F_Opaque F_Outline F_Restore_All F_Raise_Icons F_Raise_Move F_Raise_Resize F_InteractivePlace
F_AutoPlace DRBevelRectangleInvert MakeIconWindow RemoveFromReserveList CheckPath F_Inactive strtofunc MakeOverlayGCs
SetSGIScreenResourceValues MidShadows SetSGIGlobalResourceValues hsv_to_rgb SetSGIClientResourceValues anGetNames
anPutNames F_CreateRoom xrdpDoSetVisibility xrdpDoSwitchRoom anFindName F_RemoveRoom F_LeaveSetupMode xrpSetDefaultRoom
F_EnterSetupMode F_SaveConfiguration F_LoadConfiguration xrpfLoadString xraDebugPrint xrpfSaveProfiles xraSetupModeApp
xrnChangeNamed F_Room xraLookupWindowApp xrdpDoSetSameInAll xrdpDoRenameApp F_MakePermanent F_CopyGeometry
F_PasteGeometry xrprReturnString xrprReturnStatus F_SetDefaultGeometry xrdpDoSetState xrdpDoRemoveState xrdpDoBolt
F_InAllRooms F_Hide F_MakeTransient xrdpDoRemember F_AllowLocalPlacement xrprDispatchRequest xrprHandleRequests
xrdpDoGetAppName DesksState _xrpiInitAppsIter xrpiEndAppsIterator _xrpiAppsIterNext _xrpiInitRoomsIter
_xrpiRoomsIterNext xrpiEndRoomsIterator xruGetChildren xrpiEndAppStatesIterator xrpaGetApp xrpaGetRoom
_xrpiAppStatesIterNext _xrpiInitAppStatesIter xruiDoPrompt xrpaGetParts xruGetParent CreateRoomDialog
F_MakePermanent_All DeleteARoomNameProperty RoomRename DesksGeometry GetDeskFromWindowID CheckRoomsClientMessage
DeleteAppProperty xruGetState xruFindClientWindowAbove xruFindClientWindow UpdateAppProperty bgGetCurrentDeskForScreen
xraForceClient smReboot sendRebootMsg xrdpDoGetProfile xractCopyGeometry xractSetPermanence xractSetState
xractPasteGeometry xractSetSameInAll xrpaResetAppMemory xrDebugSettings xrDebugSetting xrDebugSet xrDumpDebugVars
xrpaAddAppToMemory xrpaGetAppFromMemory xractChangeSetupMode smPutLaunchInfo LaunchApp lpGetScreen lpGetCommand
lpGetHost lpGetDir LaunchAutoApps LaunchNext SendOpaqueConfigureNotify Read4DwmHints GetMinimizedWindowIcon
Process4DwmHints appRename _appInitIter appEndIterator _appIterNext appNLocalStates appDebugPrint appRemoveRoomState
appGetUpdateFunc DestroyInactiveTransientApps SetAppRoomState AppsIterate _AppsIterator LookupApp LookupActiveApp
NumActiveApps NumAllApps AppRename DebugPrintApps asCopySelected asTightenBolts asCopyProfileToReal asLoosenBolts
asDontCare asUnbolt asBolt asChangeAll asSetBolts asSetStateCorner asChangeProfileFlags asDupReal asText asWinStateText
asSetLooseBolts bgHandleSwitchDesk setBackgroundOnCurrentDesk__GPcP14StringToPixmapi
setBackgroundPropertiesOnADesk__GP14StringToPixmapPcUl setBackgroundFromStp__GP14StringToPixmapi bgHandleNewDesk
bgHandleDeleteDesk bgHandleDeskNameChange bgInit bgPropertyChanged toplevelPropertyChanged__GP10_WidgetRecPvP7_XEvent
SetDeskTextProperty__GP9_XDisplayUlT2PPci __std__needed_destruction_list __record_needed_destruction _mcount rowtobits
makedisp getdithrow rgbrowtobw getbwrow makegamtab gammawarp htDestroy htIterate htChangeHashFunc htConvertData
htResize htNumStored htSize htConvertKeys impClose impCloseFd impErrorString impPerror impOpen impOpenBufExt impOpenFd
impOpenBuf impOpenExt impOpenFdExt _impWrite _impRead impReadRowB impWriteRow impReadRow impWriteRowB _impSeekOffset
_impSeekRow _impSwapLongs _impSwapShorts _impSwapHeader _lInitIter lReKey lEndIterator _lIterNext lprGetInt lprStoreApp
lprGetGlobals lprStoreClass lprGetColor lprGetClass lprSaveInFile lprSaveInString lprLoadString lprSetChangeCallback
lprChangeName lprSave nprAddFunction nprRemoveFunction npClassStatement _npEvalStatement npComment npIgnoreStatement
npInsertStatement npAssignStatement npEvalStringExpr npCase npEvalBoolExpr npSwitchStatement npUseStatement
_npEvalBoolExpr _npEvalStringExpr npAppendCase npWriteBoolExpr npWriteCases npWriteStatement npStringTerminal
npWriteStringExpr npAppendStatement npDestroyStatement npWriteBlock npIfStatement npStringConditional npSysCommand
npUnaryExpr npEquals npEvaluate npStringConcat profileWriteRoom profileForNames profilesIterateApps profileGetComments
profileForRoomDestroy profileUpdate profileAddComment profileWriteApp profileCopyNames profileForNameDestroy parseBolts
yyerror yywrap scanUnparseString scanLineNum scanPastWhitespace scanPeek scannableMemorySeek scannableGetMemoryInfo
scannableSetMemorySize scannableSetPriv scannerText scannablePriv rxMatch rxMatchText regexMatch rgbfindindex rgbdither
bwfindindex bwdither get_colormap_property tc_bwdither tc_rgbdither get_gl_colormap tc_bwfindindex MakeSGIIconPixmap
imageErrorHandler compress ReadSGIImageFile rgbtoimg roomSetFeedback stackRenameCell roomNumApps roomNumLocalApps
roomDeactivate roomGetFeedback roomIterateApps roomIterateLocalApps stackDestroy roomChangeAppLocalState
roomCheckAppStates roomLookupManagedApp roomRenameApp roomDestroy roomDebugPrint stackGrow roomGetVisibleState
roomCheckVisibility RoomsIterate _RoomsIterNextVisible DestroyRoom DebugPrintRooms genReplaceFreedPointerData
genReplaceFreedStringData genFreeKey genDupStringData stClose stRemove stGetPrivate stSetPrivate _stCompare
uSetDebugFile uExit uSetEntryFile uEntry uScanToken uInternalError uReadCountedString uWriteCountedString
uWriteDelimitedString uDebug uFatalError uDebugNOI uSetErrorFile uInformation uAction uWarning uError __istart
```

The order follows the source files: first the often used functions of every file, then the others in the same order again.
