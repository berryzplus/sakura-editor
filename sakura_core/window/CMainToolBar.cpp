/*! @file */
/*
	Copyright (C) 2007, kobake, ryoji
	Copyright (C) 2008, kobake
	Copyright (C) 2010, Uchi, Moca
	Copyright (C) 2012, aroka, Uchi
	Copyright (C) 2018-2026, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/
#include "StdAfx.h"
#include "window/CMainToolBar.h"

#include "apiwrap/CommonControl.h"
#include "apiwrap/DarkMode.h"
#include "apiwrap/StdControl.h"
#include "config/app_constants.h"
#include "recent/CMRUFile.h"
#include "recent/CMRUFolder.h"
#include "uiparts/CImageListMgr.h"
#include "util/os.h"
#include "util/window.h"
#include "window/CEditWnd.h"

#include "CSelectLang.h"

using SGetTextResult = apiwrap::SGetTextResult;

/*!
 * @brief メッセージ取得のフック処理
 *
 * WH_GETMESSAGEとしてインストールして使う。
 *
 * ツールバーの検索ボックスを表示している間、
 * GetMessage()で取得されるMSGを横取りしてチェックする。
 *
 * ダイアログメッセージとして処理できたメッセージはWM_NULLに書き換えて無効化する。
 */
LRESULT CALLBACK CMainToolBar::SearchBox::EatMessage(
	int nCode,
	WPARAM wParam,
	LPARAM lParam
)
{
	auto pThis = getInstance();

	const auto& searchBox = pThis->m_SearchBox;

	if (auto msg = LPMSG(lParam);
		nCode == HC_ACTION &&
		wParam == PM_REMOVE &&
		msg &&
		WM_KEYFIRST <= msg->message &&
		msg->message <= WM_KEYLAST)
	{
		if (const auto hWndSearchBox = searchBox.GetHwnd();
			::IsDialogMessageW(hWndSearchBox, msg))
		{
			if (WM_KEYDOWN == msg->message)
			{
				const auto vk = UINT(msg->wParam);
				const auto cRepeat = int(LOWORD(msg->lParam));
				const auto flags = UINT(HIWORD(msg->lParam));
				searchBox.ProcSearchBox(vk, cRepeat, flags);
			}

			// 処理済みのメッセージを無効化する
			msg->message = WM_NULL;
			msg->wParam = 0;
			msg->lParam = 0;
		}
	}

	return ::CallNextHookEx(nullptr, nCode, wParam, lParam);
}

CMainToolBar::CMainToolBar(CEditWnd* pOwner)
	: m_pOwner(pOwner)
{
}

/* ツールバー作成
	@date @@@ 2002.01.03 YAZAKI m_tbMyButtonなどをCShareDataからCMenuDrawerへ移動したことによる修正。
	@date 2005.08.29 aroka ツールバーの折り返し
	@date 2006.06.17 ryoji ビジュアルスタイルが有効の場合はツールバーを Rebar に入れてサイズ変更時のちらつきを無くす
*/
void CMainToolBar::CreateToolBar()
{
	if( m_hwndToolBar )return;

	REBARINFO		rbi;
	REBARBANDINFO	rbBand;
	int				nFlag;
	TBBUTTON		tbb;
	int				i;
	int				nIdx;
	LONG_PTR		lToolType;
	nFlag = 0;

	// 2006.06.17 ryoji
	// Rebar ウィンドウの作成
	if( IsVisualStyle() ){	// ビジュアルスタイル有効
		m_hwndReBar = ::CreateWindowExW(
			WS_EX_TOOLWINDOW,
			REBARCLASSNAME, //レバーコントロール
			nullptr,
			WS_CHILD/* | WS_VISIBLE*/ | WS_CLIPSIBLINGS | WS_CLIPCHILDREN |	// 2007.03.08 ryoji WS_VISIBLE 除去
			RBS_BANDBORDERS | CCS_NODIVIDER,
			0, 0, 0, 0,
			m_pOwner->GetHwnd(),
			HMENU(size_t(IDW_REBAR)),
			m_pOwner->GetAppInstance(),
			nullptr
		);
		if (IsDarkModeActive()) {
			SetWindowTheme(m_hwndReBar, L"", L"");
			SendMessage(m_hwndReBar, RB_SETBKCOLOR, 0, DarkMode::getBackgroundColor());
		}

		if( nullptr == m_hwndReBar ){
			TopWarningMessage( m_pOwner->GetHwnd(), LS(STR_ERR_DLGEDITWND04) );
			return;
		}

		if( GetDllShareData().m_Common.m_sToolBar.m_bToolBarIsFlat ){	/* フラットツールバーにする／しない */
			PreventVisualStyle( m_hwndReBar );	// ビジュアルスタイル非適用のフラットな Rebar にする
		}

		::ZeroMemory(&rbi, sizeof(rbi));
		rbi.cbSize = sizeof(rbi);
		ApiWrap::Rebar_SetbarInfo(m_hwndReBar, &rbi);

		nFlag = CCS_NORESIZE | CCS_NODIVIDER | CCS_NOPARENTALIGN | TBSTYLE_FLAT;	// ツールバーへの追加スタイル
	}

	/* ツールバーウィンドウの作成 */
	m_hwndToolBar = ::CreateWindowExW(
		0L,
		TOOLBARCLASSNAME,
		nullptr,
		WS_CHILD/* | WS_VISIBLE*/ | WS_CLIPCHILDREN | /*WS_BORDER | */	// 2006.06.17 ryoji WS_CLIPCHILDREN 追加	// 2007.03.08 ryoji WS_VISIBLE 除去
/*		WS_EX_WINDOWEDGE| */
		TBSTYLE_TOOLTIPS |
//		TBSTYLE_WRAPABLE |
//		TBSTYLE_ALTDRAG |
//		CCS_ADJUSTABLE |
		nFlag,
		0, 0,
		0, 0,
		m_pOwner->GetHwnd(),
		HMENU(size_t(IDW_TOOLBAR)),
		m_pOwner->GetAppInstance(),
		nullptr
	);
	if( nullptr == m_hwndToolBar ){
		if( GetDllShareData().m_Common.m_sToolBar.m_bToolBarIsFlat ){	/* フラットツールバーにする／しない */
			GetDllShareData().m_Common.m_sToolBar.m_bToolBarIsFlat = FALSE;
		}
		TopWarningMessage( m_pOwner->GetHwnd(), LS(STR_ERR_DLGEDITWND05) );
		DestroyToolBar();	// 2006.06.17 ryoji
	}
	else{
		// 2006.09.06 ryoji ツールバーをサブクラス化する
		AttachWnd(m_hwndToolBar);

		// pixel数をベタ書きするとHighDPI環境でずれるのでシステム値を取得して使う
		const int cxBorder = DpiScaleX( 1 );
		const int cyBorder = DpiScaleY( 1 );
		const int cxEdge = DpiScaleX( 1 );
		const int cyEdge = DpiScaleY( 1 );
		const int cxSmIcon = DpiScaleX( 16 );
		const int cySmIcon = DpiScaleY( 16 );
		const int cxToolButton = cxBorder + cxEdge + cxSmIcon + cxEdge + cxBorder;	//22
		const int cyToolButton = cyBorder + cyEdge + cySmIcon + cyEdge + cyBorder;	//22
		ApiWrap::Toolbar_SetButtonSize( m_hwndToolBar, cxToolButton, cyToolButton );	// 2009.10.01 ryoji 高DPI対応スケーリング
		ApiWrap::Toolbar_ButtonStructSize( m_hwndToolBar, sizeof(TBBUTTON) );
		/* ツールバーにボタンを追加 */
		int count = 0;	//@@@ 2002.06.15 MIK
		int nToolBarButtonNum = 0;// 2005/8/29 aroka
		//	From Here 2005.08.29 aroka
		// はじめにツールバー構造体の配列を作っておく
		const auto nButtons = GetDllShareData().m_Common.m_sToolBar.m_nToolBarButtonNum;

		TBBUTTON* pTbbArr = new TBBUTTON[nButtons];
		for (i = 0; i < nButtons; ++i) {
			nIdx = GetDllShareData().m_Common.m_sToolBar.m_nToolBarButtonIdxArr[i];
			pTbbArr[nToolBarButtonNum] = m_pOwner->GetMenuDrawer().getButton(nIdx);
			// セパレータが続くときはひとつにまとめる
			// 折り返しボタンもTBSTYLE_SEP属性を持っているので
			// 折り返しの前のセパレータは全て削除される．
			if( (pTbbArr[nToolBarButtonNum].fsStyle & TBSTYLE_SEP) && (nToolBarButtonNum!=0)){
				if( (pTbbArr[nToolBarButtonNum-1].fsStyle & TBSTYLE_SEP) ){
					pTbbArr[nToolBarButtonNum-1] = pTbbArr[nToolBarButtonNum];
					nToolBarButtonNum--;
				}
			}
			// 仮想折返しボタンがきたら直前のボタンに折返し属性を付ける
			if( pTbbArr[nToolBarButtonNum].fsState & TBSTATE_WRAP ){
				if( nToolBarButtonNum!=0 ){
					pTbbArr[nToolBarButtonNum-1].fsState |= TBSTATE_WRAP;
				}
				continue;
			}
			nToolBarButtonNum++;
		}
		//	To Here 2005.08.29 aroka

		BITMAPINFO bminfo = {};
		BITMAPINFOHEADER& bmih = bminfo.bmiHeader;
		bmih.biSize = sizeof(BITMAPINFOHEADER);
		bmih.biWidth = (LONG)cxSmIcon;
		bmih.biHeight = -(LONG)cySmIcon;
		bmih.biPlanes = 1;
		bmih.biBitCount = 32;
		bmih.biCompression = BI_RGB;
		HDC hdc = CreateCompatibleDC(nullptr);
		m_hImageList = ImageList_Create(cxSmIcon, cySmIcon, ILC_COLOR32, nButtons, 0);
		m_hDisabledImageList = ImageList_Create(cxSmIcon, cySmIcon, ILC_COLOR32, nButtons, 0);
		for (int j = 0; j < nToolBarButtonNum; ++j) {
			TBBUTTON& tbbItem = pTbbArr[j];
			if (tbbItem.fsStyle == TBSTYLE_BUTTON || tbbItem.fsStyle == TBSTYLE_DROPDOWN) {
				uint32_t* pBits;
				HBITMAP hBMP;
				{
					hBMP = ::CreateDIBSection(hdc, &bminfo, DIB_RGB_COLORS, (void**)&pBits, nullptr, 0);
					m_pOwner->GetIcons().DrawToolIcon(pBits, tbbItem.iBitmap, true, cxSmIcon, cySmIcon);
					ImageList_Add(m_hImageList, hBMP, nullptr);
					::DeleteObject(hBMP);
				}
				{
					hBMP = ::CreateDIBSection(hdc, &bminfo, DIB_RGB_COLORS, (void**)&pBits, nullptr, 0);
					m_pOwner->GetIcons().DrawToolIcon(pBits, tbbItem.iBitmap, false, cxSmIcon, cySmIcon);
					auto ret = ImageList_Add(m_hDisabledImageList, hBMP, nullptr);
					tbbItem.iBitmap = ret;
					::DeleteObject(hBMP);
				}
			}
		}
		::DeleteDC(hdc);

		ApiWrap::Toolbar_SetImageList(m_hwndToolBar, 0, m_hImageList);
		ApiWrap::Toolbar_SetDisabledImageList(m_hwndToolBar, 0, m_hDisabledImageList);

		for( i = 0; i < nToolBarButtonNum; ++i ){
			tbb = pTbbArr[i];

			//@@@ 2002.06.15 MIK start
			switch( tbb.fsStyle )
			{
			case TBSTYLE_DROPDOWN:	//ドロップダウン
				//拡張スタイルに設定
				ApiWrap::Toolbar_SetExtendedStyle( m_hwndToolBar, TBSTYLE_EX_DRAWDDARROWS );
				ApiWrap::Toolbar_AddButtons( m_hwndToolBar, 1, &tbb );
				count++;
				break;

			case TBSTYLE_COMBOBOX:	//コンボボックス
				{
					RECT			rc;
					TBBUTTONINFO	tbi;
					TBBUTTON		my_tbb;

					switch( tbb.idCommand )
					{
					case F_SEARCH_BOX:
						if (m_SearchBox.GetHwnd()) break;
						
						//セパレータ作る
						memset_raw( &my_tbb, 0, sizeof(my_tbb) );
						my_tbb.fsStyle   = TBSTYLE_BUTTON;  //ボタンにしないと描画が乱れる 2005/8/29 aroka
						my_tbb.idCommand = tbb.idCommand;	//同じIDにしておく
						if( tbb.fsState & TBSTATE_WRAP ){   //折り返し 2005/8/29 aroka
							my_tbb.fsState |=  TBSTATE_WRAP;
						}
						ApiWrap::Toolbar_AddButtons( m_hwndToolBar, 1, &my_tbb );
						count++;

						//サイズを設定する
						tbi.cbSize = sizeof(tbi);
						tbi.dwMask = TBIF_SIZE;
						tbi.cx     = (WORD)DpiScaleX(160);	//ボックスの幅	// 2009.10.01 ryoji 高DPI対応スケーリング
						ApiWrap::Toolbar_SetButtonInfo( m_hwndToolBar, tbb.idCommand, &tbi );

						//位置とサイズを取得する
						rc.right = rc.left = rc.top = rc.bottom = 0;
						ApiWrap::Toolbar_GetItemRect( m_hwndToolBar, count-1, &rc );
						// Social Distance
						rc.left += cxBorder;
						rc.right -= cxBorder;

						//コンボボックスを作る
						if( const auto hWndSearchBox = ::CreateWindowExW(
							0L,
							WC_COMBOBOX,
							L"Combo",
							WS_CHILD | WS_VISIBLE
							| WS_TABSTOP
							| WS_VSCROLL
							| CBS_DROPDOWN
							| CBS_AUTOHSCROLL
							,
							rc.left,
							rc.top,
							rc.right - rc.left,
							(rc.bottom - rc.top) * 10,
							m_hwndToolBar,
							HMENU(INT_PTR(tbb.idCommand)),
							m_pOwner->GetAppInstance(),
							nullptr
						);
							hWndSearchBox )
						{
							m_SearchBox.AttachWnd(hWndSearchBox);

							// コンボボックスの垂直位置を調整する
							CMyRect rcCombo;
							::GetWindowRect( hWndSearchBox, &rcCombo );
							::SetWindowPos( hWndSearchBox, nullptr,
								rc.left,	//作ったときと同じ値を指定
								rc.top + (rc.bottom - rc.top - rcCombo.Height()) / 2,
								0,			//rcCombo.Width()のまま変えない
								0,			//rcCombo.Height()のまま変えない
								SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING );
						}
						break;

					default:
						break;
					}
				}
				break;

			case TBSTYLE_BUTTON:	//ボタン
			case TBSTYLE_SEP:		//セパレータ
			default:
				ApiWrap::Toolbar_AddButtons( m_hwndToolBar, 1, &tbb );
				count++;
				break;
			}
			//@@@ 2002.06.15 MIK end
		}
		ApiWrap::Toolbar_SetBitmapSize(m_hwndToolBar, cxSmIcon, cySmIcon);
		if( GetDllShareData().m_Common.m_sToolBar.m_bToolBarIsFlat ){	/* フラットツールバーにする／しない */
			lToolType = ::GetWindowLongPtr(m_hwndToolBar, GWL_STYLE);
			lToolType |= (TBSTYLE_FLAT);
			::SetWindowLongPtr(m_hwndToolBar, GWL_STYLE, lToolType);
			::InvalidateRect(m_hwndToolBar, nullptr, TRUE);
		}
		delete []pTbbArr;// 2005/8/29 aroka
	}

	// 2006.06.17 ryoji
	// ツールバーを Rebar に入れる
	if( m_hwndReBar && m_hwndToolBar ){
		// ツールバーの高さを取得する
		DWORD dwBtnSize = ApiWrap::Toolbar_GetButtonSize( m_hwndToolBar );
		DWORD dwRows = ApiWrap::Toolbar_GetRows( m_hwndToolBar );

		// バンド情報を設定する
		// 以前のプラットフォームに _WIN32_WINNT >= 0x0600 で定義される構造体のフルサイズを渡すと失敗する	// 2007.12.21 ryoji
		rbBand.cbSize = CCSIZEOF_STRUCT( REBARBANDINFO, wID );
		rbBand.fMask  = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE;
		rbBand.fStyle = RBBS_CHILDEDGE;
		rbBand.hwndChild  = m_hwndToolBar;	// ツールバー
		rbBand.cxMinChild = 0;
		rbBand.cyMinChild = HIWORD(dwBtnSize) * dwRows;
		rbBand.cx         = 250;

		// バンドを追加する
		ApiWrap::Rebar_InsertBand( m_hwndReBar, -1, &rbBand );
		::ShowWindow( m_hwndToolBar, SW_SHOW );
		DarkMode::setDarkWndSafe(m_hwndReBar);
	}

	return;
}

void CMainToolBar::DestroyToolBar()
{
	if( m_hwndToolBar )
	{
		::DestroyWindow( m_hwndToolBar );
		m_hwndToolBar = nullptr;
	}

	return;
}

/*!
 * @brief ツールチップのテキストを取得する
 *
 * @date 2007/09/08 kobake 追加
 */
void CMainToolBar::GetTooltipText(
	UINT_PTR idFrom,
	std::span<WCHAR> buffer
) const
{
	const auto nID = int(idFrom);
	auto pszBuf = std::data(buffer);
	const auto nBufCount = int(buffer.size());

	// 機能文字列の取得 -> pszBuf
	GetDocument()->m_cFuncLookup.Funccode2Name( nID, pszBuf, nBufCount );
	size_t nLen = wcsnlen( pszBuf, nBufCount );

	// 機能に対応するキー名の取得(複数)
	const auto assignedKeys = CKeyBind::GetKeyStrList(
		nID
	);

	// pszBufへ結合
	for (const auto& key : assignedKeys) {
		const auto pszKey = key.c_str();
		const auto nKeyLen = int(key.length());
		if ( nLen + 9 + nKeyLen < nBufCount ){
			wcscat_s( buffer, L"\n        " );
			wcscat_s( buffer, pszKey );
			nLen += 9 + nKeyLen;
		}
	}
}

/*! ツールバー更新用タイマーの処理
	@date 2002.01.03 YAZAKI m_tbMyButtonなどをCShareDataからCMenuDrawerへ移動したことによる修正。
	@date 2003.08.29 wmlhq, ryoji nTimerCountの導入
	@date 2006.01.28 aroka OnTimerから分離
	@date 2007.04.03 ryoji パラメータ無しにした
	@date 2008.10.05 nasukoji ツールバー更新部分を外に出した
	@date 2012.11.29 aroka OnTimerから分離したときのバグ修正
*/
void CMainToolBar::OnToolbarTimer()
{
	UpdateToolbar();	// 2008.09.23 nasukoji	ツールバーの表示を更新する
}

/*!
	@brief ツールバーの表示を更新する
	
	@note 他から呼べるようにOnToolbarTimer()より切り出した
	
	@date 2008.10.05 nasukoji
*/
void CMainToolBar::UpdateToolbar()
{
	// 印刷プレビュー中なら、何もしない。
	if( m_pOwner->IsInPreviewMode() )return;
	
	// ツールバーの状態更新
	if( !m_hwndToolBar ) return;

	const auto pShareData = GetDllShareDataPtr();
	if (!pShareData) return;

	const auto& sToolBar = pShareData->m_Common.m_sToolBar;

	for( int i = 0; i < sToolBar.m_nToolBarButtonNum; ++i )
	{
		const auto buttonId = sToolBar.m_nToolBarButtonIdxArr[i];
		auto tbButton = m_pOwner->GetMenuDrawer().getButton( buttonId );

		const auto state = ApiWrap::Toolbar_GetState( m_hwndToolBar, tbButton.idCommand );
		if (-1 == state) continue;

		WORD stateToSet = WORD(state) & ~(TBSTATE_ENABLED | TBSTATE_CHECKED);

		// 機能が利用可能か調べる
		if( IsFuncEnable( GetDocument(), pShareData, (EFunctionCode)tbButton.idCommand ) )
		{
			stateToSet |= TBSTATE_ENABLED;
		}

		// 機能がチェック状態か調べる
		if( IsFuncChecked( GetDocument(), pShareData, (EFunctionCode)tbButton.idCommand ) )
		{
			stateToSet |= TBSTATE_CHECKED;
		}

		if( state != stateToSet )
		{
			ApiWrap::Toolbar_SetState( m_hwndToolBar, tbButton.idCommand, stateToSet );
		}
	}
}

//検索ボックスを更新
void CMainToolBar::AcceptSharedSearchKey() const
{
	const auto pShareData = GetDllShareDataPtr();
	if (!pShareData) return;

	const auto& sSearch = pShareData->m_Common.m_sSearch;

	const auto hWndSearchBox = m_SearchBox.GetHwnd();
	if (!hWndSearchBox) return;

	// 2013.05.28 Combo_ResetContentだとちらつくのでDeleteStringでリストだけ削除
	while (ApiWrap::Combo_GetCount(hWndSearchBox) > 0) {
		ApiWrap::Combo_DeleteString(hWndSearchBox, 0);
	}
	const CRecentSearch searchKeys{};
	const auto nSize = searchKeys.GetItemCount();
	for( int i = 0; i < nSize; i++ )
	{
		ApiWrap::Combo_AddString( hWndSearchBox, searchKeys.GetItemText(i) );
	}

	const auto& view = GetActiveView();

	LPCWSTR pszText;
	if (const auto& curSearchKey = view.m_strCurSearchKey;
		curSearchKey.empty() ||
		sSearch.m_bInheritKeyOtherView &&
		view.m_nCurSearchKeySequence < sSearch.m_nSearchKeySequence)
	{
		pszText = CRecentSearch().GetItemText(0);
	}
	else
	{
		pszText = curSearchKey.c_str();
	}

	if (const auto result = GetSearchKey();
		0 != result.buffer.compare(pszText))
	{
		apiwrap::SetWindowTextW(hWndSearchBox, pszText);
	}
}

SGetTextResult CMainToolBar::GetSearchKey() const
{
	return m_SearchBox.GetSearchKey();
}

/*!
 * @brief ツールバーの検索ボックスにフォーカスを移動する.
 * 
 * @date 2006.06.04 yukihane 新規作成
 */
void CMainToolBar::SetFocusSearchBox() const
{
	const auto hWndSearchBox = m_SearchBox.GetHwnd();
	if (!hWndSearchBox) return;
	::SetFocus(hWndSearchBox);
}

/*!
 * @brief ドロップダウンメニュー(開く)
 *
 * 旧 CEditWnd::CreateFileDropDownMenu
 *
 * @date 2002/06/15 MIK
 * @date 2009/02/03 ryoji アクセスキー有効化のため hwnd -> GetHwnd() に変更
 */
int	CMainToolBar::TrackFileDropDownMenu(
	UINT uFlags,
	LONG x,
	LONG y
) const
{
	auto& m_cMenuDrawer = m_pOwner->GetMenuDrawer();

	m_cMenuDrawer.ResetContents();

	/* 空メニューを作る */
	const auto hMenuTop = ::CreatePopupMenu();

	/* MRUリストのファイルのリストをメニューにする */
	const CMRUFile cMRU;
	const auto hMenu = cMRU.CreateMenu( hMenuTop, &m_cMenuDrawer );
	if( cMRU.MenuLength() > 0 )
	{
		m_cMenuDrawer.MyAppendMenuSep( hMenu, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr, FALSE );
	}

	/* 最近使ったフォルダーのメニューを作成 */
	const CMRUFolder cMRUFolder;
	const auto hMenuPopUp = cMRUFolder.CreateMenu( &m_cMenuDrawer );
	if ( cMRUFolder.MenuLength() > 0 )
	{
		//	アクティブ
		m_cMenuDrawer.MyAppendMenu( hMenu, MF_BYPOSITION | MF_STRING | MF_POPUP, (UINT_PTR)hMenuPopUp, LS(F_FOLDER_USED_RECENTLY), L"" );
	}
	else
	{
		//	非アクティブ
		m_cMenuDrawer.MyAppendMenu( hMenu, MF_BYPOSITION | MF_STRING | MF_POPUP | MF_GRAYED, (UINT_PTR)hMenuPopUp, LS(F_FOLDER_USED_RECENTLY), L"" );
	}

	m_cMenuDrawer.MyAppendMenuSep( hMenu, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr, FALSE );

	/* 履歴の管理のメニューを作成 */
	m_cMenuDrawer.MyAppendMenu( hMenu, MF_BYPOSITION | MF_STRING, F_FAVORITE, L"", L"M", FALSE );
	m_cMenuDrawer.MyAppendMenuSep( hMenu, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr, FALSE );

	m_cMenuDrawer.MyAppendMenu( hMenu, MF_BYPOSITION | MF_STRING, F_FILENEW, L"", L"N", FALSE );
	m_cMenuDrawer.MyAppendMenu( hMenu, MF_BYPOSITION | MF_STRING, F_FILENEW_NEWWINDOW, L"", L"M", FALSE );
	m_cMenuDrawer.MyAppendMenu( hMenu, MF_BYPOSITION | MF_STRING, F_FILEOPEN, L"", L"O", FALSE );

	// メニューハンドルをスマートポインターに入れる
	MenuHolder menuHolder{ hMenuTop };

	const auto nId = m_pOwner->TrackPopupMenu(
		hMenu,
		uFlags
		| TPM_RETURNCMD
		| TPM_LEFTBUTTON
		,
		x,
		y,
		m_pOwner->GetHwnd()
	);

	return nId;
}

/*!
 * @brief ツールバーの検索ボックスの検索キーを更新する.
 * 
 * @return 更新に成功した場合は true, それ以外は false
 */
bool CMainToolBar::UpdateSearchKey() const
{
	auto result = GetSearchKey();
	if (!result) return false;

	if (result.buffer.length() < _MAX_PATH) {
		//検索キーを登録
		CSearchKeywordManager().AddToSearchKeyArr(result.c_str());
	}

	auto& view = GetActiveView();

	view.m_strCurSearchKey = std::move(result.buffer);
	view.m_bCurSearchUpdate = true;
	view.ChangeCurRegexp();

	return true;
}

/*!
 * @brief サブクラス化したツールバーのメッセージ配送
 *
 * @param hWnd [in] 宛先ウインドウのハンドル
 * @param uMsg [in] メッセージコード
 * @param wParam [in, opt] 第1パラメーター
 * @param lParam [in, opt] 第2パラメーター
 * @returns 処理結果 メッセージコードにより異なる
 *
 * @author ryoji
 * @date 2006.09.06 ryoji
 */
LRESULT CMainToolBar::DispatchEvent(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg)
	{
	case WM_COMMAND:
		if (const auto notifyCode = UINT(HIWORD(wParam));
			CBN_SETFOCUS == notifyCode)
		{
			m_pOwner->SetCurrentFocus(F_SEARCH_BOX);

			return 0L;
		}
		else if (CBN_KILLFOCUS == notifyCode)
		{
			m_pOwner->SetCurrentFocus(0);

			//フォーカスがはずれたときに検索キーにしてしまう。
			UpdateSearchKey();

			return 0L;
		}
		break;

	// WinXP Visual Style のときにツールバー上でのマウス左右ボタン同時押しで無応答になる
	//（マウスをキャプチャしたまま放さない） 問題を回避するために右ボタンを無視する
	case WM_RBUTTONDOWN:
	case WM_RBUTTONUP:
		return 0L;				// 右ボタンの UP/DOWN は本来のウィンドウプロシージャに渡さない

	case WM_REFLECT_NOTIFY:
		if (const auto pNMHDR = LPNMHDR(lParam);
			TTN_NEEDTEXT == pNMHDR->code)
		{
			// ツールチップをクリアする
			m_ToolTipText.clear();
			m_ToolTipText.resize(256);

			const auto lptip = LPTOOLTIPTEXT(pNMHDR);
			GetTooltipText(lptip->hdr.idFrom, std::span{ m_ToolTipText.data(), m_ToolTipText.length() + 1 });
			lptip->lpszText = std::data(m_ToolTipText);
		}
		else if (const auto pNmToolBar = LPNMTOOLBARW(pNMHDR);
			TBN_DROPDOWN == pNMHDR->code)
		{
			const auto rcButton = pNmToolBar->rcButton;

			POINT pt{};
			pt.x = rcButton.left;
			pt.y = rcButton.bottom;
			::ClientToScreen(hWnd, &pt);

			const auto nId = TrackFileDropDownMenu(
				TPM_TOPALIGN
				| TPM_LEFTALIGN
				,
				pt.x,
				pt.y
			);

			if (nId) {
				ExecEditorCommand(nId);
			}
		}
		return 0L;

	default:
		break;
	}

	// あとはデフォルトに任せる
	return Base::DispatchEvent(hWnd, uMsg, wParam, lParam);
}

/*!
 * @brief WM_DESTROYハンドラ
 *
 * WM_DESTROYはDestroyWindow関数によるウインドウ破棄中にポストされます。
 * このメッセージに戻り値はありません。
 *
 * @note このメッセージに戻り値はありません。
 */
void CMainToolBar::OnDestroy(HWND hWnd)
{
	if (const auto hWndSearchBox = m_SearchBox.GetHwnd())
	{
		m_pOwner->SetCurrentFocus(0);

		::DestroyWindow(hWndSearchBox);
	}

	if (m_hwndReBar)
	{
		::DestroyWindow(m_hwndReBar);
		m_hwndReBar = nullptr;
	}

	if (m_hImageList)
	{
		ImageList_Destroy(m_hImageList);
		m_hImageList = nullptr;
	}

	if (m_hDisabledImageList)
	{
		ImageList_Destroy(m_hDisabledImageList);
		m_hDisabledImageList = nullptr;
	}

	Base::OnDestroy(hWnd);
}

bool CMainToolBar::SearchBox::AttachWnd(
	HWND hWnd
)
{
	if (!Base::AttachWnd(hWnd)) return false;

	m_hWnd = hWnd;

	m_hHook = ::SetWindowsHookExW(
		WH_GETMESSAGE,
		&EatMessage,
		nullptr,
		::GetCurrentThreadId()
	);

	if (!m_hHook) return false;

	LOGFONT lf{ m_This.m_pOwner->GetLogfont() };

	lf.lfHeight			= DpiPointsToPixels(-9); // Jan. 14, 2003 genta ダイアログにあわせてちょっと小さく	// 2009.10.01 ryoji 高DPI対応（ポイント数から算出）
	lf.lfWidth			= 0;
	lf.lfEscapement		= 0;
	lf.lfOrientation	= 0;
	lf.lfWeight			= FW_NORMAL;
	lf.lfItalic			= FALSE;
	lf.lfUnderline		= FALSE;
	lf.lfStrikeOut		= FALSE;
	lf.lfOutPrecision	= OUT_TT_ONLY_PRECIS;		// Raster Font を使わないように

	m_hFont = ::CreateFontIndirectW(&lf);
	if (m_hFont)
	{
		SetWindowFont(hWnd, m_hFont, TRUE);
	}

	//検索ボックスを更新
	m_This.AcceptSharedSearchKey();

	CDialog::SetComboBoxDeleter(hWnd, &m_cRecentSearch);

	return true;
}

SGetTextResult CMainToolBar::SearchBox::GetSearchKey() const
{
	return apiwrap::GetWindowTextW(m_hWnd);
}

/*! 検索ボックスでの処理 */
void CMainToolBar::SearchBox::ProcSearchBox(UINT vk, int cRepeat, UINT flags) const
{
	UNREFERENCED_PARAMETER(cRepeat);
	UNREFERENCED_PARAMETER(flags);

	auto& cEditWnd = GetEditWnd();
	auto& view = GetActiveView();

	const auto hEditWnd = cEditWnd.GetHwnd();

	if (VK_RETURN == vk)  //リターンキー
	{
		//検索キーワードを取得して更新
		if (!m_This.UpdateSearchKey()) return;

		//検索ボックスを更新	// 2010/6/6 Uchi
		m_This.AcceptSharedSearchKey();

		//先にフォーカスを移動しておかないとキャレットが消える
		SetFocus(view.GetHwnd());

		// 検索開始時のカーソル位置登録条件を変更 02/07/28 ai start
		view.m_ptSrchStartPos_PHY = GetCaret().GetCaretLogicPos();
		// 02/07/28 ai end

		//次を検索
		FORWARD_WM_COMMAND(hEditWnd, F_SEARCH_NEXT, nullptr, 0, cEditWnd.DispatchEvent);
	}
	else if (VK_TAB == vk)	//タブキー
	{
		//フォーカスを移動
		//	2004.10.27 MIK IME表示位置のずれ修正
		::SetFocus(hEditWnd);
	}
}

/*!
 * @brief WM_DESTROYハンドラ
 *
 * WM_DESTROYはDestroyWindow関数によるウインドウ破棄中にポストされます。
 * このメッセージに戻り値はありません。
 */
void CMainToolBar::SearchBox::OnDestroy(HWND hWnd)
{
	m_hFont = nullptr;

	if (m_hHook) {
		::UnhookWindowsHookEx(m_hHook);

		m_hHook = nullptr;
	}

	Base::OnDestroy(hWnd);
}
