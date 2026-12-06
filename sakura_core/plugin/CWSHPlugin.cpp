/*!	@file
	@brief WSHプラグインクラス

*/
/*
	Copyright (C) 2009, syat
	Copyright (C) 2018-2022, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/
#include "StdAfx.h"
#include "plugin/CWSHPlugin.h"
#include "plugin/CPluginIfObj.h"
#include "macro/CWSHManager.h"
#include "CSelectLang.h"

// デストラクタ
CWSHPlugin::~CWSHPlugin(void)
{
	for( CPlug::ArrayIter it = m_plugs.begin(); it != m_plugs.end(); it++ ){
		delete *it;
	}
}

//プラグイン定義ファイルを読み込む
bool CWSHPlugin::ReadPluginDef( CDataProfile *cProfile, CDataProfile *cProfileMlang )
{
	ReadPluginDefCommon( cProfile, cProfileMlang );

	//WSHセクションの読み込み
	cProfile->IOProfileData<bool>( PII_WSH, PII_WSH_USECACHE, m_bUseCache );

	//プラグの読み込み
	ReadPluginDefPlug( cProfile, cProfileMlang );

	//コマンドの読み込み
	ReadPluginDefCommand( cProfile, cProfileMlang );

	//オプション定義の読み込み	// 2010/3/24 Uchi
	ReadPluginDefOption( cProfile, cProfileMlang );

	//文字列定義の読み込み
	ReadPluginDefString( cProfile, cProfileMlang );

	return true;
}

//オプションファイルを読み込む
bool CWSHPlugin::ReadPluginOption( [[maybe_unused]] CDataProfile *cProfile )
{
	return true;
}

//プラグを実行する
bool CWSHPlugin::InvokePlug(
	CEditView* view,
	CPlug& plug,
	CWSHIfObj::List& params
)
{
	auto wshHolder = std::unique_ptr<CWSHMacroManager>();

	auto& wshPlug = static_cast<CWSHPlug&>(plug);

	auto pWsh = m_Wsh ? m_Wsh.get() : nullptr;

	// キャッシュを使わない、または、キャッシュがない場合
	if (!m_bUseCache ||
		!pWsh)
	{
		CFilePath path( plug.m_cPlugin.GetFilePath( plug.m_sHandler ).c_str() );

		pWsh = (CWSHMacroManager*)CWSHMacroManager::Creator( path.GetExt( true ) );
		if( pWsh == nullptr ){ return false; }

		// 一旦スマートポインターに入れる
		wshHolder.reset(pWsh);

		if (const auto bLoadResult = pWsh->LoadKeyMacro(G_AppInstance(), path);
			!bLoadResult)
		{
			ErrorMessage( nullptr, LS(STR_WSHPLUG_LOADMACRO), static_cast<const WCHAR*>(path) );
			return false;
		}

		// キャッシュを更新する
		if (m_bUseCache) {
			m_Wsh.swap(wshHolder);
		}
	}

	auto disp = CIfObj::make_instance<CPluginIfObj>(*this);
	auto& cPluginIfo = (CPluginIfObj&)*disp;
	cPluginIfo.SetPlugIndex( plug.m_id );	//実行中プラグ番号を提供
	pWsh->AddParam( &cPluginIfo );

	pWsh->AddParam( params );			//パラメータを追加

	pWsh->ExecKeyMacro2( view, FA_NONRECORD | FA_FROMMACRO );

	pWsh->ClearParam();

	return true;
}
