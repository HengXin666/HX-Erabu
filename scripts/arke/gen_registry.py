import os
HERE=os.path.dirname(os.path.abspath(__file__))
REPO=os.path.abspath(os.path.join(HERE,"..",".."))
import json
d=json.load(open(os.path.join(HERE,'rows.json'))); rows=d['rows']; loc=d['loc']
def zh(k, **kw):
    v=loc.get(k)
    s=(v[0] or v[1]) if v else None
    if s is None: return None
    for a,b in kw.items(): s=s.replace('%{'+a+'}',b)
    return s.replace('Arke','HX-Erabu').replace('Windows 文件资源管理器','Dolphin')
PAGES=[('General','settings.page_general','sliders-horizontal'),('Appearance','settings.appearance','palette'),('Browsing','settings.page_browsing','folder'),
 ('TabsWindows','settings.page_tabs_windows','picture-in-picture-2'),('SidebarHome','settings.page_sidebar_home','panel-left'),('FileOps','settings.page_file_ops','copy'),
 ('Search','settings.search','search'),('ContextMenu','settings.context_menu','list'),('Shortcuts','settings.shortcuts','zap'),
 ('Integration','settings.page_integration','monitor'),('About','settings.about','info')]
GROUPS={'Startup':'settings.group_startup','Data':'settings.group_data','Colors':'settings.group_colors','Type':'settings.group_type','Shown':'settings.group_shown',
 'Clicking':'settings.group_clicking','ViewSort':'settings.group_view_sort','Details':'settings.group_details','Tabs':'settings.group_tabs','Windows':'settings.group_windows',
 'Sidebar':'settings.group_sidebar','Copy':'settings.group_file_ops','Delete':'settings.group_delete','Index':'settings.search_index','Scope':'settings.search_scope',
 'Network':'settings.search_network','Ranking':'settings.search_ranking','WindowsShell':'settings.group_desktop_linux','Programs':'settings.group_programs','AboutAdvanced':'settings.group_advanced'}
# choices: setting -> [(value, zh)]
C={
 'theme':[('system','settings.theme_system'),('light','settings.theme_light'),('dark','settings.theme_dark')],
 'dark_shade':[('black','settings.theme_dark'),('gray','settings.theme_gray'),('pure','settings.theme_pure_black')],
 'density':[('compact','density.compact'),('standard','density.standard'),('comfortable','density.comfortable')],
 'tint':[('none','tint.none'),('accent','tint.accent'),('paper','tint.paper'),('white','tint.white')],
 'nav_scope':[('across_tabs','settings.nav_scope_across'),('within_tab','settings.nav_scope_within')],
 'sort_by':[('name','col.name'),('modified','col.modified'),('type','col.type'),('size','col.size'),('created','col.created')],
 'sort_descending':[('false','settings.ascending'),('true','settings.descending')],
 'folders':[('first','settings.folders_first'),('always_first','settings.folders_always_first'),('mixed','settings.folders_mixed')],
 'full_dates':[('false','!简短'),('true','!完整')],
 'decimal_sizes':[('false','settings.size_units_binary'),('true','settings.size_units_decimal')],
 'tab_layout':[('vertical','settings.tabs_side'),('horizontal','settings.tabs_top')],
 'new_tab':[('go_to_folder','settings.new_tab_box'),('home','settings.new_tab_home'),('current_folder','cmd.new_tab'),('folder','settings.chosen_folder')],
 'last_tab':[('close_window','settings.last_tab_close'),('home','settings.last_tab_home')],
 'start_location':[('home','settings.start_home'),('last_folder','settings.start_last'),('last_session','settings.start_session'),('home_page','home.title'),('folder','settings.chosen_folder')],
 'drag_default':[('explorer','settings.drag_default_explorer'),('copy','settings.drag_default_copy')],
 'search_default':[('here','scope.here'),('subfolders','scope.subfolders'),('computer','scope.computer')],
 'copy_path_style':[('quoted','settings.copy_path_quoted'),('plain','settings.copy_path_plain'),('slash','settings.copy_path_slash')],
 'ui_scale':[(str(x),'!%d%%'%x) for x in [80,90,100,110,125,150]],
 'text_size':[('','!跟随系统')]+[(str(x),'!%d%%'%x) for x in [90,100,110,125,150,175,200]],
 'font_weight':[(str(x),'!%d'%x) for x in [300,400,500,600]],
 'default_view':[('details','settings.view_details'),('list','view.list'),('icons','view.icons'),('columns','settings.view_columns'),('photos','settings.view_photos')],
}
# kind per row key
KIND={'theme':'theme','accent':'accent','tint':'choice','background':'background','font':'font','backup':'action:backup','reset-all':'action:resetAll',
 'dark-style':'choice','font-weight':'choice','text-size':'choice','ui-scale':'choice','density':'choice',
 'home-shown':'homePart:home','home-favorites':'homePart:favorites','home-drives':'homePart:drives','home-network':'homePart:network',
 'shortcuts':'shortcuts','own-commands':'action:ownCommands','about-header':'about','settings-file':'action:settingsFile','report':'action:report',
 'setup-guide':'action:welcome','new-tab-folder':'folder:new_tab_folder','start-folder':'folder:start_folder','default-view':'choice',
 'external-preview':'text','external-copy':'text'}
SETTING_OVERRIDE={'default-view':'default_view','home-shown':'home_hidden','home-favorites':'home_hidden','home-drives':'home_hidden','home-network':'home_hidden','background':'background_image','font':'font','new-tab-folder':'new_tab_folder','start-folder':'start_folder','text-size':'text_size'}
# rows HX-Erabu does not take, with why (Linux / no such feature)
NOT={
 'portable-general':'HX-Erabu 没有便携模式 (Arke 只在 arke.exe 旁有 data 时显示)',
 'portable-integration':'HX-Erabu 没有便携模式',
 'language':'HX-Erabu 只有中文界面, 没有 Arke 的多语言 (arke_lang)',
 'autostart':'Linux: hx-erabu.service (systemd 用户服务) 随会话常驻, 不另设开机启动',
 'tray-icon':'Linux: HX-Erabu 常驻时零 CPU, 不放托盘图标 (AGENTS.md idle 规则)',
 'keep-running':'Linux: 门户服务本来就常驻 (hx-erabu.service)',
 'material':'Mica/Acrylic 是 Windows 11 的材质; Arke 在 Linux 也不显示 (material_shown = mica_available)',
 'file-icons':'HX-Erabu 只用系统图标主题 (IconTheme.cpp); Arke 自绘的图标集没有迁移',
 'show-protected':'“受保护的系统文件” 是 Windows 属性, Linux 没有',
 'fast-copy':'Arke 只在 Windows 显示 (cfg!(windows))',
 'fast-recycle':'Arke 只在 Windows 显示 (cfg!(windows))',
 'tags':'Arke 的标签 (tags.rs) 没有迁移到 HX-Erabu',
 'win-e':'Windows 专属 (Win+E)',
 'start-menu':'Linux: 桌面文件与图标由 hx-erabu --install-integration 总是装上 (Integration.cpp)',
 'external-preview-switch':'Arke 只在 Windows 显示',
 'uninstall':'Windows 专属; Linux 用 hx-erabu-setup 卸载',
 'update':'更新走 hx-erabu-setup update (AGENTS.md), 不在应用内',
 'update-route':'更新走 hx-erabu-setup update (AGENTS.md)',
 'whats-new':'HX-Erabu 没有应用内的版本说明页 (docs/releases/*.md)',
 'whats-new-auto':'HX-Erabu 没有应用内的版本说明页',
 'layout':'布局编辑器 (layout.rs) 归窗口/工具栏区域',
 'index-status':'Arke 的索引服务 (crates/indexd) 没有迁移',
 'search-service':'Arke 的索引服务 (crates/indexd) 没有迁移',
 'search-skip-build':'Arke 的索引服务 (crates/indexd) 没有迁移',
 'search-drives':'Arke 的索引服务 (crates/indexd) 没有迁移',
 'search-net-auto':'Arke 的索引服务 (crates/indexd) 没有迁移',
 'search-net-places':'Arke 的索引服务 (crates/indexd) 没有迁移',
 'global-search':'Arke 的索引服务 (crates/indexd) 没有迁移',
}
# area that wires the consumer (other agents); '' = this PR
OWNER={}
for k in ['show-extensions','show-thumbnails','network-thumbnails','status-marks','folder-sizes','single-click','point-to-select','show-checkboxes','status-chip','double-click-up','default-view','sort-by','sort-direction','folders','folder-views','columns','dates','size-units','kb-sizes','group-rows','details-tree','hide-dotfiles']: OWNER[k]='listview'
for k in ['archives-as-folders']: OWNER[k]='archive'
for k in ['nav-scope','swipe-nav','tabs','double-click-closes-tab','one-tab-per-folder','new-tab','new-tab-folder','last-tab','start','start-folder','single-window']: OWNER[k]='window'
for k in ['sidebar-peek','sidebar-follow','recycle-pinned']: OWNER[k]='sidebar'
for k in ['drag-default','queue-same-drive','verify-copies','confirm-recycle','warn-extension','expand-more-options','copy-path-style','menu-order','context-menu','external-copy','takeover']: OWNER[k]='menu-ops'
for k in ['search-default','search-history']: OWNER[k]='pathbar'
for k in ['external-preview']: OWNER[k]='preview'
def cs(s): return '"'+s.replace('\\','\\\\').replace('"','\\"')+'"' if s is not None else 'nullptr'
out=[]
for r in rows:
    key=r['key']
    setting=SETTING_OVERRIDE.get(key) or (r['holds'][1] if r['holds'] and r['holds'][1]!='custom' else '')
    kind=KIND.get(key)
    if not kind:
        if r['holds'] and r['holds'][0]=='on_off': kind='toggle'
        elif setting in C: kind='choice'
        elif r['holds'] and r['holds'][0]=='user_data': kind='custom'
        else: kind='custom'
    title=zh(r['title']) or zh('settings.'+key.replace('-','_')) or key
    if key=='autostart': title='开机时启动'
    if key=='start-menu': title=zh('settings.start_menu_linux') or '添加到应用程序菜单'
    if key=='takeover': title=zh('settings.takeover').replace('Arke','HX-Erabu') if zh('settings.takeover') else title
    desc=zh(r['title']+'_desc') if r['title'] else None
    if key=='accent': desc=zh('settings.accent_desc')
    if key=='background': desc=zh('settings.background_desc')
    if key=='text-size' : pass
    if key=='font-weight' and not title: title='字体粗细'
    choices=[(v,(l[1:] if l.startswith('!') else zh(l))) for v,l in C.get(setting,[])]
    if key=='dates': choices=[('false','简短'),('true','完整')]
    out.append(dict(key=key,page=r['page'],group=r['group'],order=r['order'],sub=r['sub'],setting=setting,kind=kind,title=title,desc=desc,
        choices=choices,words=r['words'],titlekey=r['title'],line=r['line'],draw=r['drawref'],not_=NOT.get(key,''),owner=OWNER.get(key,'') if key not in NOT else ''))
json.dump(out,open(os.path.join(HERE,'registry.json'),'w'),ensure_ascii=False,indent=1)
# C++
L=[]
L.append('// GENERATED by scripts/arke/gen_registry.py from Arke\'s settings table (crates/app/src/workspace/settings_panel/registry.rs, rev df73254)')
L.append('// and its zh-CN words (crates/app/locales/*.yml). One row per Arke row, in Arke\'s order; edit the generator, not this file.')
L.append('#include "SettingsRegistry.h"\n\nnamespace erabu {\n')
L.append('const QList<SettingsPageDef> &SettingsRegistry::pages()\n{\n    static const QList<SettingsPageDef> all{')
for pid,t,icon in PAGES:
    L.append('        {%s, %s, %s},'%(cs(pid),cs(zh(t)),cs(icon)))
L.append('    };\n    return all;\n}\n')
L.append('QString SettingsRegistry::groupTitle(const QString &group)\n{')
for g,t in GROUPS.items():
    L.append('    if (group == QLatin1String(%s))\n        return %s;'%(cs(g),cs(zh(t) if g!='WindowsShell' else (zh(t) or '桌面'))))
L.append('    return {};\n}\n')
L.append('const QList<SettingsRowDef> &SettingsRegistry::rows()\n{\n    static const QList<SettingsRowDef> all{')
for o in out:
    ch='{'+', '.join('{%s, %s}'%(cs(v),cs(l or v)) for v,l in o['choices'])+'}'
    en=[loc.get(o['titlekey'],(None,None))[1]] if o.get('titlekey') else []
    words=[w if not w.startswith(('settings.','tag.')) else (zh(w) or w) for w in o['words']]+[e for e in en if e]
    ws='{'+', '.join(cs(w) for w in words)+'}'
    L.append('        {%s, %s, %s, %d, %s, %s, %s, %s, %s, %s, %s, %d, %s, %s},'%(
        cs(o['key']),cs(o['page']),cs(o['group']),o['order'],'true' if o['sub'] else 'false',cs(o['setting']),cs(o['kind']),
        cs(o['title']),cs(o['desc'] or ''),ch,ws,o['line'],cs(o['not_']),cs(o['owner'])))
L.append('    };\n    return all;\n}\n\n} // namespace erabu')
open(os.path.join(REPO,'src/core/SettingsRegistryData.cpp'),'w').write('\n'.join(L)+'\n')
print(len(out)); 
for o in out: print(o['key'],o['kind'],o['setting'],o['title'],'|',(o['desc'] or '')[:30],'|',o['not_'][:20],o['owner'])
