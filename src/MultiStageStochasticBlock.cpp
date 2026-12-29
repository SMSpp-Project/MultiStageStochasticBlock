/*--------------------------------------------------------------------------*/
/*---------------- File MultiStageStochasticBlock.cpp ----------------------*/
/*--------------------------------------------------------------------------*/
/** @file
 * Implementation of the MultiStageStochasticBlock class.
 *
 * \author Antonio Frangioni \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 *
 * \author Donato Meoli \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 *
 * \copyright &copy; by Antonio Frangioni and Donato Meoli
 */
/*--------------------------------------------------------------------------*/
/*---------------------------- IMPLEMENTATION ------------------------------*/
/*--------------------------------------------------------------------------*/
/*------------------------------ INCLUDES ----------------------------------*/
/*--------------------------------------------------------------------------*/

#include "MultiStageStochasticBlock.h"

#include "AbstractBlock.h"

#include <algorithm>

/*--------------------------------------------------------------------------*/
/*------------------------- NAMESPACE AND USING ----------------------------*/
/*--------------------------------------------------------------------------*/

using namespace SMSpp_di_unipi_it;

/*--------------------------------------------------------------------------*/
/*----------------------------- STATIC MEMBERS -----------------------------*/
/*--------------------------------------------------------------------------*/

// register MultiStageStochasticBlock to the Block factory
SMSpp_insert_in_factory_cpp_1( MultiStageStochasticBlock );

/*--------------------------------------------------------------------------*/
/*------------------ METHODS of MultiStageStochasticBlock ------------------*/
/*--------------------------------------------------------------------------*/

void MultiStageStochasticBlock::generate_objective( Configuration * objc )
{
 if( objective_generated() ) // objective has already been generated
  return;                   // nothing to do

 // the objectives of all inner TwoStageStochasticBlock, summed: the outer and
 // inner probabilities are the weights of their Objective [see deserialize()]
 for( auto * block : v_Block )
  if( block ) block->generate_objective( objc );

 Block::generate_objective( objc );

 set_objective_generated();

} // end( MultiStageStochasticBlock::generate_objective )

/*--------------------------------------------------------------------------*/
/*------- METHODS FOR PRINTING & SAVING THE MultiStageStochasticBlock ------*/
/*--------------------------------------------------------------------------*/

void MultiStageStochasticBlock::print( std::ostream & output ,
                                       char vlvl ) const
{
 output << std::endl << "MultiStageStochasticBlock with ";

 if( v_Block.empty() )
  output << "no inner Block";
 else
  output << v_Block.size() << " sub-Block" << std::endl;
}  // end( MultiStageStochasticBlock::print )

/*--------------------------------------------------------------------------*/

void MultiStageStochasticBlock::serialize( netCDF::NcGroup & group ) const
{
 Block::serialize( group );

 // type
 group.putAtt( "type" , "MultiStageStochasticBlock" );

 // NumberSubBlocks
 group.addDim( "NumberSubBlocks" , get_number_scenarios() );

 // inner TwoStageStochasticBlock, one per outer scenario
 // the weight of the Objective of each inner Block is the one it has read
 // times its outer-stage probability [see deserialize()], which is written
 // apart: the inner Block is written with the weight it has read
 for( Index i = 0 ; i < get_number_scenarios() ; ++i ) {
  auto sub_group = group.addGroup( "Block_" + std::to_string( i ) );
  auto sub = get_sub_Block( i );
  sub->serialize( sub_group );
  if( ( i < f_sub_block_probabilities.size() ) &&
      ( f_sub_block_probabilities[ i ] != 1 ) ) {
   const double w = sub->get_objective_weight() /
                    f_sub_block_probabilities[ i ];
   if( w == 1 )
    nc_del_att( sub_group.getId() , NC_GLOBAL , "ObjectiveWeight" );
   else
    sub_group.putAtt( "ObjectiveWeight" , netCDF::NcDouble() , w );
   }
 }

 // shared scenario tree, if the shared-tree input format is in use
 if( f_scenario_tree ) {
  auto sg_group = group.addGroup( "ScenarioGenerator" );
  f_scenario_tree->serialize( sg_group );
 }

 // outer-stage scenario probabilities (optional)
 if( ! f_sub_block_probabilities.empty() )
  SMSpp_di_unipi_it::serialize< double >( group , f_sub_block_probabilities ,
                                          "SubBlockProbabilities" ,
                                          "NumberSubBlocks" );

 // AbstractPath(s) to the first-stage static here-and-now variables
 if( ! v_paths_to_static_vars.empty() ) {
  auto static_path_group = group.addGroup( "StaticAbstractPath" );
  AbstractPath::serialize( v_paths_to_static_vars , static_path_group );
 }

}  // end( MultiStageStochasticBlock::serialize )

/*--------------------------------------------------------------------------*/

AbstractBlock * MultiStageStochasticBlock::get_Benders_form( void )
{
 const std::vector< TwoStageStochasticBlock * > chain = { this };

 // everything is checked before anything is touched
 if( ! check_Benders_level( chain ) )
  return( nullptr );

 auto root = new AbstractBlock();
 v_NB_cost.clear();
 v_NB_father.clear();
 v_NB_wrap.clear();
 build_Benders_level( chain , root , {} );
 return( root );

 }  // end( MultiStageStochasticBlock::get_Benders_form )

/*--------------------------------------------------------------------------*/

void MultiStageStochasticBlock::give_back_Benders_form( AbstractBlock * form )
{
 if( ! form )
  return;

 // each leaf goes back under its father, out of a wrapper that must not
 // delete it with itself
 for( Index k = 0 ; k < v_NB_wrap.size() ; ++k )
  give_back_Benders_leaf( v_NB_wrap[ k ] , v_NB_father[ k ] );

 // the coupling refers to the Variable of the leaves, which are alive,
 // and it is taken out of them before the form goes
 delete_Benders_form( form );

 give_back_Benders_cost( v_NB_cost );
 v_NB_father.clear();
 v_NB_wrap.clear();

 }  // end( MultiStageStochasticBlock::give_back_Benders_form )

/*--------------------------------------------------------------------------*/

std::vector< std::vector< ColVariable * > >
MultiStageStochasticBlock::stage_variables( Block * leaf ,
		 const std::vector< TwoStageStochasticBlock * > & chain )
{
 std::vector< std::vector< ColVariable * > > sv;
 std::vector< ColVariable * > seen;
 for( auto node : chain ) {
  std::vector< ColVariable * > cur;
  for( const auto & p : node->get_paths_to_static_here_and_now_vars() ) {
   const auto nv = p->get_number_elements< ColVariable >( leaf );
   for( Index j = 0 ; j < nv ; ++j ) {
    auto v = p->get_element< ColVariable >( leaf , j );
    if( std::find( seen.begin() , seen.end() , v ) == seen.end() ) {
     seen.push_back( v );
     cur.push_back( v );
     }
    }
   }
  sv.push_back( std::move( cur ) );
  }
 return( sv );

 }  // end( MultiStageStochasticBlock::stage_variables )

/*--------------------------------------------------------------------------*/

bool MultiStageStochasticBlock::check_Benders_level(
		 const std::vector< TwoStageStochasticBlock * > & chain )
{
 auto node = chain.back();

 // all the leaves below the node have as many Variable of each stage, and
 // the first stage has some
 const Index L = node->get_number_leaves();
 if( ! L )
  return( false );
 std::vector< Index > size;
 for( Index i = 0 ; i < L ; ++i ) {
  auto leaf = node->get_leaf_block( i );
  if( ! leaf )
   return( false );
  const auto sv = stage_variables( leaf , chain );
  if( ! i ) {
   if( sv.front().empty() )
    return( false );
   for( const auto & v : sv )
    size.push_back( v.size() );
   }
  else
   for( Index s = 0 ; s < sv.size() ; ++s )
    if( sv[ s ].size() != size[ s ] )
     return( false );
  }

 // the sub-Block of a MultiStageStochasticBlock are stochastic in turn
 auto msb = dynamic_cast< MultiStageStochasticBlock * >( node );
 if( ! msb )
  return( true );
 for( Index l = 0 ; l < msb->get_number_scenarios() ; ++l ) {
  auto inner = dynamic_cast< TwoStageStochasticBlock * >(
						     msb->get_sub_Block( l ) );
  if( ! inner )
   return( false );
  auto next = chain;
  next.push_back( inner );
  if( ! check_Benders_level( next ) )
   return( false );
  }
 return( true );

 }  // end( MultiStageStochasticBlock::check_Benders_level )

/*--------------------------------------------------------------------------*/

void MultiStageStochasticBlock::build_Benders_level(
		 const std::vector< TwoStageStochasticBlock * > & chain ,
		 AbstractBlock * b , const std::vector< ColVariable * > & up )
{
 auto node = chain.back();
 const Index k = chain.size();
 const auto sv0 = stage_variables( node->get_leaf_block( 0 ) , chain );

 /* the copy of the Variable of the stages before, coupled to the master
  * above; it is fixed (bounded above, if the recourse is declared
  * monotone) by that and costs nothing, hence it need not be integer and
  * takes its value at the optimum: the master is then continuous if the
  * Variable of its stage are, and gives the cut of the master above */

 std::vector< ColVariable > * anc = nullptr;
 if( k > 1 ) {
  std::vector< ColVariable * > ref;
  for( Index s = 0 ; s + 1 < k ; ++s )
   ref.insert( ref.end() , sv0[ s ].begin() , sv0[ s ].end() );
  anc = add_Benders_copies( b , ref , "x" , "x bound" , false );
  add_Benders_link( b , Benders_pointers( *anc ) , up , "link" ,
		    monotone_recourse() );
  }

 // the Variable of the stage of the node, with their cost in the node
 auto own = add_Benders_copies( b , sv0[ k - 1 ] ,
				k > 1 ? "y" : "x" ,
				k > 1 ? "y bound" : "design bound" );
 std::vector< double > c( own->size() , 0 );
 for( Index i = 0 ; i < node->get_number_leaves() ; ++i ) {
  const auto sv = stage_variables( node->get_leaf_block( i ) , chain );
  for( Index j = 0 ; j < c.size() ; ++j )
   c[ j ] += take_Benders_cost( sv[ k - 1 ][ j ] , node , v_NB_cost );
  }
 add_Benders_objective( b , *own , c , anc );

 // what the Block below are coupled to: the stages up to this one
 auto all = anc ? Benders_pointers( *anc ) : std::vector< ColVariable * >();
 const auto ownp = Benders_pointers( *own );
 all.insert( all.end() , ownp.begin() , ownp.end() );

 // a MultiStageStochasticBlock: one sub-Block per inner Block, weighted as
 // the inner Block is in the node
 if( auto msb = dynamic_cast< MultiStageStochasticBlock * >( node ) ) {
  for( Index l = 0 ; l < msb->get_number_scenarios() ; ++l ) {
   auto inner = static_cast< TwoStageStochasticBlock * >(
						     msb->get_sub_Block( l ) );
   auto sub = new AbstractBlock( b );
   const double w = inner->get_objective_weight( node );
   if( w != 1 )
    sub->set_objective_weight( w );
   auto next = chain;
   next.push_back( inner );
   build_Benders_level( next , sub , all );
   b->add_nested_Block( sub );
   }
  return;
  }

 // a TwoStageStochasticBlock: one wrapper per leaf, coupled to all the
 // stages
 for( Index i = 0 ; i < node->get_number_leaves() ; ++i ) {
  auto leaf = node->get_leaf_block( i );
  const auto sv = stage_variables( leaf , chain );
  std::vector< ColVariable * > lv;
  for( const auto & v : sv )
   lv.insert( lv.end() , v.begin() , v.end() );
  auto wrap = add_Benders_wrapper( b , leaf , node , v_NB_father );
  add_Benders_link( wrap , lv , all , "link" , monotone_recourse() );
  v_NB_wrap.push_back( wrap );
  }

 }  // end( MultiStageStochasticBlock::build_Benders_level )

/*--------------------------------------------------------------------------*/
/*-------------- End File MultiStageStochasticBlock.cpp --------------------*/
/*--------------------------------------------------------------------------*/
